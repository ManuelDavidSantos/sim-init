#include <errno.h>
#include <stdlib.h>
#include <sys/reboot.h>
#include <sys/stat.h>
#include <sys/types.h>
#include <sys/syscall.h>
#include <linux/reboot.h>
#include <unistd.h>
#include <fcntl.h>
#include <wait.h>
#include <pthread.h>
#include <stdio.h>
#include <signal.h>
#include "string.h"

#define NAMESIZE 1024
#define PATHSIZE 1024
#define LINESIZE 1024
#define MAXSVARGC 10
#define SERVICE_PATH "/etc/service/"
volatile sig_atomic_t pwroff = 0;

void sigusr1_handler(int signum){
  pwroff = 1;
}

void sigchld_handler(int signum) {
  // Save errno to avoid it being clobbered by the handler
  int saved_errno = errno;
  
  // Reap all available zombie children
  while (waitpid(-1, NULL, WNOHANG) > 0) {
    // Loop continues as long as there are children to reap
  }
  
  // Restore errno
  errno = saved_errno;
}

int run_proc(char *name, int n_len, char *path, int p_len){
  
  int length = n_len+p_len; 
  char p_name[length];
  
  strcpy(p_name,path); 
  strcat(p_name,name);
  
  char * argv[] = {
    p_name,
    NULL
  };

  pid_t pid = fork();
  if(pid < 0){
    perror("Error forking process\n");
    exit(0);
  }
  if(pid == 0){
    printf("\nexecuting:%s\n",p_name);
    fflush(stdout);
    
    execvp(p_name,argv);

    perror("\nFailed to execvp \n");
    exit(0);
  }
  return 0;
}

pid_t run_sproc(char *argv[]){
  
  pid_t pid = fork();
  if(pid < 0){
    perror("Error forking process\n");
    return -1;
  }
  if(pid == 0){
    execvp("/bin/supervised",argv);

    perror("\nFailed to execvp \n");
    _exit(1);
  }
  
  return pid;
}

int setup(pid_t my_pid,char * envp[]){

  const char * prog[2];
  
  prog[0] = "/etc/sim-init/basics";
  prog[1] = "./core/basics";
  
  int option = (my_pid == 1) ? 0 : 1;

  char * argv[] = {
    "basics",
    NULL
  };  
 
  pid_t pid = fork();

  if(pid < 0){
    perror("Error forking process\n");
    exit(0);
  }
  if(pid == 0){
    execve(prog[option], argv , envp);
    
    perror("Failed to setup\n");
    exit(0);
  }
  
  if(pid > 0){
    int status;
    waitpid(pid, &status, 0);  // Block until setup finishes
    if(WIFEXITED(status) && WEXITSTATUS(status) != 0) {
        fprintf(stderr, "Setup failed with exit code %d\n", WEXITSTATUS(status));
    }
  }

  return 0;
}

int power_off(pid_t *list, int len, char  * envp[], int do_reboot){
  char * argv[] = {
    "shutdown",
    NULL
  };  
 
  pid_t pid = fork();

  if(pid < 0){
    perror("Error forking process\n");
    exit(0);
  }
  if(pid == 0){
    execve("/etc/sim-init/shutdown", argv , envp);
    
    perror("Failed to shutdown\n");
    exit(0);
  }
  
  if(pid > 0){
    int status;
    waitpid(pid, &status, 0);  // Block until setup finishes
    if(WIFEXITED(status) && WEXITSTATUS(status) != 0) {
        fprintf(stderr, "Shutdown failed with exit code %d\n", WEXITSTATUS(status));
    }
  }
  

  kill(-1, SIGKILL);
  sync();
  void *vargs =NULL;
  if(do_reboot == 0){
    syscall(SYS_reboot,LINUX_REBOOT_MAGIC1,LINUX_REBOOT_MAGIC2,LINUX_REBOOT_CMD_POWER_OFF,vargs);
  }else{
    syscall(SYS_reboot,LINUX_REBOOT_MAGIC1,LINUX_REBOOT_MAGIC2,LINUX_REBOOT_CMD_RESTART,vargs);
  }

  return 0;
}


int main(int argc, char * argv[], char * envp[]){
  
  pid_t my_pid = getpid();

  pid_t plist[4096];
  int plist_len = 0;
  
  printf("\n RUNNING\n");
  fflush(stdout);
  
  setup(my_pid,envp);
  
  printf("\nSETUP DONE\n");
  fflush(stdout);
  
  // run default runlevel
  char * rlpaths[2] = {
    "/etc/sim-init/r0",
    "./core/r0"
  };
 
  FILE *fd;
  
  if(my_pid == 1){
    fd = fopen(rlpaths[0],"r");
  }else{
    fd = fopen(rlpaths[1],"r");
  }
  
  if (fd == NULL){
    perror("\nFile could not be opened\n");
    return 1;
  }

  int cur = 1;
  int errlog = 0;
  int line_size = 0;
  int nameflag = 0;
  int svargc = 0;
  char *token;
  char line[LINESIZE];
  char name[NAMESIZE];
  char path[PATHSIZE] = SERVICE_PATH;
  char svarg[MAXSVARGC][NAMESIZE];
  const char *delims = " ";

  // TODO: ADD PARAMS BEFORE PATH and NAME
  char * svargv[MAXSVARGC + 4] = {
    "supervised",
  };
 
  /*
    Obtengo 1 linea, la guardo en line, agrego '\0' al final
    Parseo la linea, token por token separando segun ' '
    El primer token es name, el resto son argumentos
    Los argumentos se guardan en svarg[i][j]
    Cuando token llega a NULL es porque termine de parsear
    Entonces agrego los svarg a svargv desde la posicion 1 hasta svargc + 1,
    luego agrego path y name
  */
  while(cur != EOF){
    
    cur = fgetc(fd);
    if(cur != '\n' && cur != EOF){// READ UNTIL WE GET A LINE
      if(line_size + 1 < LINESIZE){
        line[line_size] = cur;
        line[line_size + 1] = '\0';
        line_size++;
        //printf("%s\n",line);
      }else{
        // TODO: add error handling, should read until '\n' without saving
        fprintf(stderr,"Line size maximum reached, skipping line\n");
        errlog = 1;
      }
    }else{ // WE HAVE A LINE, NOW WE PARSE
      /*
      LINES LOOK LIKE: <service> [PARAM1] [PARAM2] ... [PARAMN]
      <service>
      <service> -o
      <service> -o -d dep1 dep2 dep3
      <service> -d dep1 dep2 dep3
      */
      if(line_size == 0){
        if(cur == EOF){
          // we reached the end of r0
          break;
        }else{
          // we read an empty line, skipping
          fprintf(stderr,"Empty read, skipping line\n");
          errlog = 1;
        }
      }
      token = strtok(line,delims);
      while(!errlog && token != NULL){ // WE READ UNTIL END OF LINE

        if(nameflag == 0){ // IF token is <service>
          strncpy(name,token,NAMESIZE);
          nameflag = 1;
        }else{ // IF token is PARAM
          if(svargc < MAXSVARGC){
            strncpy(svarg[svargc],token,NAMESIZE);
            svargc++;
          }else{ // WE OVERFLOWED ARGUMENT COUNT in SVARGV
            fprintf(stderr,"Error, max argument count reached, skipping line\n");
            errlog = 1;
          }
        }
        token = strtok(NULL,delims);

      }
      if(!errlog){
        for(int i = 0; i < svargc; i++){
          svargv[i + 1] = svarg[i];
        }
        strcat(path,name);
        strcat(path,"/");
        strcat(path,name);
        svargv[svargc + 1] = path;
        svargv[svargc + 2] = name;
        run_sproc(svargv);
      }
      
      svargc = 0;
      for(int i = 1; i<MAXSVARGC + 4; i++){
        svargv[i] = NULL;
      }
      nameflag = 0;
      line_size = 0;
      line[0] = '\0';
      errlog = 0;
      strcpy(path,SERVICE_PATH);
    }
  
  }

  fclose(fd);

  // REAPER
  
  // Set up the SIGCHLD handler
  struct sigaction sa,sa2;

  memset(&sa, 0, sizeof(sa));
  sa.sa_handler = sigchld_handler;
  sigemptyset(&sa.sa_mask);
  sa.sa_flags = SA_RESTART | SA_NOCLDSTOP;  // Don't reap STOPPED processes

  if (sigaction(SIGCHLD, &sa, NULL) == -1) {
      perror("sigaction(SIGCHLD)");
      return 1;
  }
  
  memset(&sa2, 0, sizeof(sa2));
  sa2.sa_handler = sigusr1_handler;
  sigemptyset(&sa2.sa_mask);
  sa2.sa_flags = 0;  // Don't reap STOPPED processes

  if (sigaction(SIGUSR1, &sa2, NULL) == -1) {
      perror("sigaction(SIGUSR1)");
      return 1;
  }

  sigset_t block, orig;
  sigemptyset(&block);
  sigaddset(&block, SIGCHLD);

  if (sigprocmask(SIG_BLOCK, &block, &orig) == -1) {
      perror("sigprocmask");
      return 1;
  }

  while (1) {
    sigsuspend(&orig);
    if(pwroff == 1){
      int reboot = 0;
      struct stat st = {0};
      if(stat("/var/log/services/reboot", &st) == 0){
        reboot = 1;
      }
      power_off(plist,plist_len,envp,reboot);
    }
  }
  return 0;
}




