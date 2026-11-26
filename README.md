# SimpleInit

A simple init scheme for UNIX based operating systems

### Manual de Uso

El sistema actual está configurado para funcionar de dos formas distintas, usando el supervisor junto al init o solamente operando con el init y dejando la supervisión a discreción del administrador. Es recomendable emparejar SimpleInit con Supervised para aprovechar la máxima funcionalidad del esquema y es la configuración esperada por el manual.

#### Archivos necesarios

SimpleInit y Supervised consisten de un solo binario cada uno, ambos residen en `/bin`, además el binario de SimpleInit debe ser apuntado en la configuración del sistema como PID 1. Los archivos de configuración se almacenan en `/etc/sim-init/`, estos consisten de `r0`, `basics` y `shutdown`. Los archivos `basics` y `shutdown` deben ser ejecutables, en el ejemplo son scripts en bash, `basics` realiza la configuración inicial y todas las tareas _"básicas"_ para el funcionamiento del sistema, en cambio `shutdown` prepara al sistema para apagarse antes de que SimpleInit llame al kernel a apagar el equipo. Los runlevels del sistema se configurarán en archivos `rN`, donde N es el nivel. Actualmente solo hay soporte para un único runlevel por lo que solo hace falta tener `r0` en el directorio. Hace falta un directorio services en `/var/log/` para que supervised pueda funcionar. Finalmente algunas utilidades del sistema se almacenaran también en `/bin/`. Entonces la estructura del sistema de archivos se verá de este modo:


```
/bin/
|   sim-init
|   supervised
|   power-off
|   re-boot
...
/var/
|   log/
|   |   services/
...
/etc/
|   sim-init/
|   |       r0
|   |       basics
|   |       shutdown
|   service/
|   |       <SERVICE_NAME>/
|   |       |              <SERVICE_NAME>
|   |       |              config

```
El archivo `r0` se configura con el siguiente formato:

La sintaxis del archivo se compone de bloques consecutivos con la siguiente estructura:

```
<FILE_NAME> [OPTIONS]
<FILE_NAME_2> [OPTIONS]
<FILE_NAME_3> [OPTIONS]
...
```

Donde:
FILE_NAME
    Es una línea de texto que NO CONTIENE "/".
    Representa el nombre de un ejecutable o script ubicado en `/etc/service/<FILE_NAME>/` (ej. dbus, tty1).

OPTIONS
    Pueden ser las opciones envíadas a supervised, por ejemplo `o` hace que el servicio se ejecute como un oneshot.

#### Señales admitidas

El supervisor pude recibir las siguientes señales:

- SIGUSR1 (10): Le indica al supervisor que debe terminar la ejecución de su servicio. El supervisor envía `SIGTERM` en primera instancia y `SIGKILL` si el servicio se reusa a terminar su ejecución a tiempo.

El init puede recibir las siguientes señales:

- SIGUSR1 (10): Inicia la secuencia de apagado del sistema. Se pueden usar `power-off` y `re-boot` como utilidades para este propósito.

### Usage Manual

The current system is configured to operate in two distinct modes: using the supervisor alongside the init, or operating solely with the init and leaving the system's supervision to the administrator's discretion. It is recommended to pair SimpleInit with Supervised to take advantage of this scheme's maximum functionality and it is the configuration expected by the manual.

#### Required Files

SimpleInit and Supervised each consist of a single binary; both reside in `/bin`. Additionally, the SimpleInit binary must be set in the system configuration as PID 1. The configuration files are stored in `/etc/sim-init/`, consisting of `r0`, `basics`, and `shutdown`. The `basics` and `shutdown` files must be executable; in the example, they are bash scripts. `basics` performs the initial configuration and all _"basic"_ tasks for the system's functionality, whereas `shutdown` prepares the system to power off before SimpleInit calls the kernel to power-off the machine. System runlevels are configured in `rN` files, where N is the level. Currently, there is only support for a single runlevel, so only `r0` is needed in the directory. The supervisor needs a `services` directory in `/var/log/` to store service logs. Some system utilities will be stored in `/bin/` too. Therefore, the file system structure will look like this:

```
/bin/
|   sim-init
|   supervised
|   power-off
|   re-boot
...
/var/
|   log/
|   |   services/
...
/etc/
|   sim-init/
|   |       r0
|   |       basics
|   |       shutdown
|   service/
|   |       <SERVICE_NAME>/
|   |       |              <SERVICE_NAME>
|   |       |              config

```

The r0 file is configured with the following format:

The file syntax consists of consecutive blocks with the following structure:

```
<FILE_NAME> [OPTIONS]
<FILE_NAME_2> [OPTIONS]
<FILE_NAME_3> [OPTIONS]
...
```

Where:

FILE_NAME
    Is a line of text that DOES NOT CONTAIN "/".
    It represents the name of an executable or script located in `/etc/service/<FILE_NAME>/` (e.g., dbus, tty1).

OPTIONS
    Can be the options passed to supervised, for example `o` makes the service run as a oneshot.

#### Admitted signals

The supervisor can handle the following signals:

- SIGUSR1 (10): It directs the supervisor to terminate its own service. The supervisor first attempts to send `SIGTERM`, if the service refuses to stop after a set time it force-stops the process with `SIGKILL`.

The init can handle the following signals:

- SIGUSR1 (10): It initiates the system's shutdown sequence. The `power-off` and `re-boot` wrapper utilities can be used for this purpouse.

## TODO

- [x] supervisor must create an up file in /var/log/services/
- [x] sim-init must read just a service name list, all services are to be defined in /etc/services/<service>/
- [ ] supervisor must have the option to read a configuration file for it instead of receiving configuration flags
    - [ ] supervisor has an error it must be able to parse deps before or after "-o" flag
- [ ] supervisor config file must be able to state a dependency list
- [ ] fix strcat, change to snprintf
