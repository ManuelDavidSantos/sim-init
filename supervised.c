#include <errno.h>
#include <fcntl.h>
#include <signal.h>
#include <stdatomic.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/types.h>
#include <sys/stat.h>
#include <sys/wait.h>
#include <sys/prctl.h>
#include <time.h>
#include <unistd.h>
#include "stddef.h"

#define STDIN 0
#define STDOUT 1
#define STDERR 2

/*
Read argv[1] for path to  binary
Open pipe
Fork
...
CHILD
Redirect stdout to write end of pipe
Exec binary
...
FATHER
Read pipe
Write to file if specified

*/

// USAGE
// supervised [path/to/file] <file_name>
volatile sig_atomic_t kill_signal_received = 0;
volatile sig_atomic_t child_exit_status = 0;
volatile sig_atomic_t service_returned_unexpectedly = 0;

pid_t childpid;
// TODO: differentiate CHILDPID from other PIDs reaped here since
// we may reap helper processes but the main service might still be running so
// we need to only set service_returned_unexpectedly if childpid was reaped
void sigchld_handler(int signum){
  int saved_errno = errno;
  int status,aux_status;
  pid_t pid;
  // Reap all available zombie children
  while ((pid = waitpid(-1, &aux_status, WNOHANG)) > 0) {
    if(pid == childpid){
      // Main service exited
      status = aux_status;
      if (WIFEXITED(status)) {
        // Exited normally (e.g., bash script finished)
        child_exit_status = WEXITSTATUS(status);
      } else if (WIFSIGNALED(status)) {
        // Killed by a signal (e.g., segfault, SIGKILL)
        child_exit_status = 128 + WTERMSIG(status); // Standard bash convention
      } else {
        // Should not happen with WNOHANG, but just in case
        child_exit_status = -1; 
      }
      service_returned_unexpectedly = 1;
    }
  }
  
  // Restore errno
  errno = saved_errno;
}

void sigusr_handler(int signum){
  kill_signal_received = 1;
}

int set_service_state_down(char *argv[], int optnum){
  
  char srv_path[256]="/var/log/services/";
  strcat(srv_path, argv[optnum+ 1]);

  struct stat st = {0};
  if(stat(srv_path, &st) == -1){
    return -3;
  }

  strcat(srv_path,"/up");
 
  if(stat(srv_path, &st) == -1){
    return -2;
  } 
  
  if(remove(srv_path) != 0){
    return -1;
  }

  return 0;

}

int set_service_state_up(char *argv[], int optnum){
  
  char srv_path[256]="/var/log/services/";
  strcat(srv_path, argv[optnum+ 1]);
  struct stat st = {0};
  if(stat(srv_path, &st) == -1){
    if(mkdir(srv_path,0700) == -1){
      return -1;
    }
  }

  strcat(srv_path,"/up");
  
  int fd = open(srv_path, O_CREAT | O_RDONLY | O_CLOEXEC, 0644);
  close(fd);
  return 0;

}


/*
Opens the /var/log/services/<service>/log file to redirect output and errors into
*/
int open_log(char *argv[],int optnum){
  
  char log_path[256]="/var/log/services/";
  strcat(log_path, argv[optnum+ 1]);

  struct stat st = {0};
  if(stat(log_path, &st) == -1){
    if(mkdir(log_path,0700) == -1){
      return -1;
    }
  }    
  strcat(log_path,"/log");

  int fd = open(log_path, O_APPEND | O_CREAT | O_WRONLY | O_CLOEXEC, 0644);
  int fd_null = open("/dev/null", O_RDWR);
  dup2(fd_null, STDIN);
  dup2(fd, STDERR);
  dup2(fd, STDOUT);
  close(fd_null);
  close(fd);
  return 0;
}

int run_service(char *argv[],int optnum){
  pid_t mypid = fork();

  if(mypid < 0){
    fprintf(stderr,"Failed to fork the service\n");
    _exit(1);
  }
  if(mypid==0){
    //CHILD
    
    setpgid(0,0);

    open_log(argv,optnum);

    char * args[] = {
      argv[optnum + 1],
      NULL
    };

    sigset_t all;
    sigfillset(&all);
    sigprocmask(SIG_UNBLOCK, &all, NULL);

    if(execvp(argv[optnum], args) < 0){
      _exit(1);
    }
  }
  if(mypid > 0){
    setpgid(mypid,mypid);
    return mypid;
  }

  return -1;
}

int check_service_status(char *argv){
  char srv_path[256]="/var/log/services/";
  strcat(srv_path,argv);
  strcat(srv_path,"/up");
  struct stat st = {0};
  if(stat(srv_path, &st) == -1){
     return 1;
  }else{
    return 0;
  }
}

int main(int argc, char *argv[], char *envp[]){
  if(argc < 3){
    perror("Not enough arguments provided\n");
    exit(1);
  }
  
  int one_shot = 0;
  int parse_deps = 0;
  int path_i = 0;
  // Get opts !!
  int opt; 
  while((opt = getopt(argc,argv,"od")) != -1){
    switch(opt){
      case 'o':{
        one_shot = 1;
        break;
      }
      case 'd':{
        parse_deps = 1;
        break;
      }
      default:{
        fprintf(stderr,"Unknown option %s\n",argv[optind-1]);
        return 1;
        break;
      }
    }
  }
  /*
  supervised /path/to/file file
  supervised -o /path/to/file file
  supervised -d dep1 dep2 /path/to/file file
  supervised -o -d dep1 dep2 dep3 /path/to/file file
  */
  path_i = optind;
  int timeout = 0;
  struct timespec required;
  required.tv_nsec = 500000000;
  required.tv_sec = 0;
  if(parse_deps){
    path_i = argc - 2;
    for (int i = optind; i < argc - 2; i++) {
      timeout = 0;
      // check_service_status returns 1 if stat failed at the service directory or at the up
      // this may fail if the dependency doesn't exist or doesn't have a directory created in var/log/service/
      while(check_service_status(argv[i]) == 1){
        nanosleep(&required, NULL);
        timeout++;
        if(timeout >= 5){
          fprintf(stderr,"[ %s ] Service dependency wait timedout\n",argv[i]);
          exit(1);
        }
      }
    }
  }
  //step 1
  
  if (prctl(PR_SET_CHILD_SUBREAPER, 1) == -1) {
    perror("prctl(PR_SET_CHILD_SUBREAPER)");
  }
  
  pid_t aux_pid  = fork();
  if(aux_pid<0){
    perror("Failed to fork on step 1\n");
    exit(1);
  }
  if(aux_pid>0){
    _exit(0); // Shell regains control
  }

  if(setsid()<0){
    perror("Failed to become session leader\n");
    exit(1);
  }

  chdir("/");
  umask(027);
  
  //step 2
  
  // TODO: add up down handling here, we should correctly set the service down before rerunning it in case we fail and the up file is still existing

  childpid = run_service(argv,path_i);

  if(childpid == -1){
    perror("Failed to start service\n");
    exit(1);
  }
  
  // TODO: add error handling here, it should not exit the supervisor like this if we already launched the service successfully
  if(set_service_state_up(argv,path_i) == -1){
    perror("Failed to set service state\n");
    exit(1);
  }else{
    // TODO: Also print timestamp
    printf("[ %s ] UP\n",argv[path_i + 1]);
  }
  
  struct sigaction susr1,schld;

  memset(&susr1, 0, sizeof(susr1));
  susr1.sa_handler = sigusr_handler;
  sigemptyset(&susr1.sa_mask);
  susr1.sa_flags = 0;
  if(sigaction(SIGUSR1, &susr1, NULL) == -1) {
      perror("Error: cannot handle SIGUSR1");
      exit(EXIT_FAILURE);
  }
  if(sigaction(SIGTERM, &susr1, NULL) == -1) {
      perror("Error: cannot handle SIGTERM");
      exit(EXIT_FAILURE);
  }  
  memset(&schld, 0, sizeof(schld));
  schld.sa_handler = sigchld_handler;
  sigemptyset(&schld.sa_mask);
  schld.sa_flags = SA_RESTART | SA_NOCLDSTOP;
  if(sigaction(SIGCHLD, &schld, NULL) == -1) {
      perror("Error: cannot handle SIGCHLD");
      exit(EXIT_FAILURE);
  } 

  sigset_t sigs,block;
  sigemptyset(&block);
  sigaddset(&block,SIGUSR1);  // block ony has SIGUSR1
  if(sigprocmask(SIG_BLOCK,&block,&sigs) == -1) {
    // We obtain a set of signals to receive from (block UNION sigs)
    perror("Error blocking signals\n");
    return 1;
  }

  int status;
  pid_t cpid = -5;
  while(kill_signal_received == 0){
    if(service_returned_unexpectedly == 1){
      if(one_shot){
        //service finished, maybe successfully, we must handle and finish
        if(child_exit_status == 0){ // exited successfully
          service_returned_unexpectedly = 0;
        }else{
          fprintf(stderr,"[ %s ] oneshot service returned unexpectedly with code: %i\n",argv[path_i + 1],child_exit_status);
        }
        // Set kill_signal_received so it gets out of the loop
        kill_signal_received = 1;
      }else{
        // Service failed and we need to restart
        childpid = run_service(argv,path_i);
        if(childpid == -1){
          perror("Failed to start service\n");
          exit(1);
        }
        service_returned_unexpectedly = 0;
        child_exit_status = 0;
      }
    }
    if(kill_signal_received == 0 && service_returned_unexpectedly == 0){
      sigsuspend(&sigs);
    }
  }
  
  if(one_shot == 0){
    kill(-childpid,SIGTERM);
    int count = 0;
    while(cpid != childpid && cpid > 0 && count < 50){
      cpid = waitpid(-1,&status,WNOHANG);
      usleep(100000);
      count++;
    }
    kill(-childpid,SIGKILL);
    while((cpid = waitpid(-1,&status,WNOHANG)) > 0);
    //PARENT
    
  }
  
  int down_state = set_service_state_down(argv,path_i);
  switch(down_state) {
    case 0:
      {
        break;
      }
    case -3:
      {
        fprintf(stderr,"Failed to set service state DOWN: Service directory doesn't exist.\n");
        exit(1);
        break;
      }
    case -2:
      {
        fprintf(stderr,"Failed to set service state DOWN: File up doesn't exist.\n");
        exit(1);
        break;
      }
    case -1:
      {
        fprintf(stderr,"Failed to set service state DOWN: Failed to remove up file.\n");
        exit(1);
        break;
      }
    default:
      {
        fprintf(stderr,"Unexpected error setting service DOWN\n");
        exit(1);
        break;
      }
  }
  printf("[ %s ] DOWN\n",argv[path_i + 1]);
  if(child_exit_status != 0){
    return 1;
  }else{
    return 0;
  }
}




