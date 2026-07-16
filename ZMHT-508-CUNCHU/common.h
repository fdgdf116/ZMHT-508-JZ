#ifndef __COMMON_H_
#define __COMMON_H_

#include <stdio.h>
#include <string.h>
#include <assert.h>
#include <limits.h>
#include <stdarg.h>
#include <time.h>
#include <pthread.h>
#include <unistd.h>
#include <sys/socket.h>
#include <netinet/tcp.h>
#include <netinet/in.h>
#include <arpa/inet.h>
#include <sys/stat.h>
#include <dirent.h>
#include <sys/ioctl.h>
#include <stdlib.h>
#include <signal.h>
#include <semaphore.h>
#include <fcntl.h>
#include <sys/mman.h>
#include <sys/time.h>
#include <sys/timerfd.h>
#include <limits.h>
#include <errno.h>
/* #include <chrono> */

#define FAIL -1
#define OK 0

#define ASSERT assert
#define MAX_PATH_LENGTH	256
#define CPU_NUMS 4
#define DOWNLOAD_PATH "/run/media/mmcblk1p1/"
#define ArmSoftwareVersion "ZMHT202203_VC1010R1011_1108"

#endif /* __COMMON_H_ */
