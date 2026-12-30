/*
 * dc-tool, a tool for use with the dcload serial loader
 *
 * Copyright (C) 2001 Andrew Kieschnick <andrewk@napalm-x.com>
 *
 * This program is free software; you can redistribute it and/or modify
 * it under the terms of the GNU General Public License as published by
 * the Free Software Foundation; either version 2 of the License, or
 * (at your option) any later version.
 *
 * This program is distributed in the hope that it will be useful,
 * but WITHOUT ANY WARRANTY; without even the implied warranty of
 * MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
 * GNU General Public License for more details.
 *
 * You should have received a copy of the GNU General Public License
 * along with this program; if not, write to the Free Software
 * Foundation, Inc., 675 Mass Ave, Cambridge, MA 02139, USA.
 *
 */

#include "config.h"

#ifdef WITH_BFD
#include <bfd.h>
#else
#include <libelf.h>
#endif

#include <sys/types.h>
#include <sys/stat.h>
#include <fcntl.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#ifdef _WIN32
#include <windows.h>
#else
#ifdef __linux__
#ifndef __GLIBC__
/* musl libc */
#include <asm/ioctls.h>
#endif
#include <asm/termbits.h>
#include <sys/ioctl.h>
#else
#include <termios.h>
#endif
#endif

#include <sys/time.h>
#include <unistd.h>
#include <utime.h>
#ifdef __MINGW32__
#include <winsock.h>
#else
#include <arpa/inet.h>
#include <sys/socket.h>
#endif
#ifdef __APPLE__
#include <IOKit/serial/ioss.h>
#include <sys/ioctl.h>
#endif
#ifdef __FreeBSD__
#include <netinet/in.h>
#endif
#include "minilzo.h"
#include "syscalls.h"
#include "dc-io.h"

int _nl_msg_cat_cntr;

/* GNU Debugger (GDB) */
int gdb_socket_started = 0;
#ifndef __MINGW32__
int gdb_server_socket = -1;
int socket_fd = 0;
#else
/* Winsock SOCKET is defined as an unsigned int, so -1 won't work here */
SOCKET gdb_server_socket = 0;
SOCKET socket_fd = 0;
#endif

#define INITIAL_SPEED   57600

#define DCLOADBUFFER    16384 /* was 8192 */
#ifdef _WIN32
#define DATA_BITS       8
#define PARITY_SET      NOPARITY
#define STOP_BITS       ONESTOPBIT
#endif

#define VERSION PACKAGE_VERSION

#ifndef O_BINARY
#define O_BINARY 0
#endif

#define HEAP_ALLOC(var,size) \
        long __LZO_MMODEL var [ ((size) + (sizeof(long) - 1)) / sizeof(long) ]

static HEAP_ALLOC(wrkmem, LZO1X_1_MEM_COMPRESS);

#ifndef HAVE_GETOPT
/* The following code for getopt is from the libc-source of FreeBSD,
 * it might be changed a little bit.
 * Florian Schulze (florian.proff.schulze@gmx.net)
 */

/*
 * Copyright (c) 1987, 1993, 1994
 *      The Regents of the University of California.  All rights reserved.
 *
 * Redistribution and use in source and binary forms, with or without
 * modification, are permitted provided that the following conditions
 * are met:
 * 1. Redistributions of source code must retain the above copyright
 *    notice, this list of conditions and the following disclaimer.
 * 2. Redistributions in binary form must reproduce the above copyright
 *    notice, this list of conditions and the following disclaimer in the
 *    documentation and/or other materials provided with the distribution.
 * 3. All advertising materials mentioning features or use of this software
 *    must display the following acknowledgement:
 *      This product includes software developed by the University of
 *      California, Berkeley and its contributors.
 * 4. Neither the name of the University nor the names of its contributors
 *    may be used to endorse or promote products derived from this software
 *    without specific prior written permission.
 *
 * THIS SOFTWARE IS PROVIDED BY THE REGENTS AND CONTRIBUTORS ``AS IS'' AND
 * ANY EXPRESS OR IMPLIED WARRANTIES, INCLUDING, BUT NOT LIMITED TO, THE
 * IMPLIED WARRANTIES OF MERCHANTABILITY AND FITNESS FOR A PARTICULAR PURPOSE
 * ARE DISCLAIMED.  IN NO EVENT SHALL THE REGENTS OR CONTRIBUTORS BE LIABLE
 * FOR ANY DIRECT, INDIRECT, INCIDENTAL, SPECIAL, EXEMPLARY, OR CONSEQUENTIAL
 * DAMAGES (INCLUDING, BUT NOT LIMITED TO, PROCUREMENT OF SUBSTITUTE GOODS
 * OR SERVICES; LOSS OF USE, DATA, OR PROFITS; OR BUSINESS INTERRUPTION)
 * HOWEVER CAUSED AND ON ANY THEORY OF LIABILITY, WHETHER IN CONTRACT, STRICT
 * LIABILITY, OR TORT (INCLUDING NEGLIGENCE OR OTHERWISE) ARISING IN ANY WAY
 * OUT OF THE USE OF THIS SOFTWARE, EVEN IF ADVISED OF THE POSSIBILITY OF
 * SUCH DAMAGE.
 */

int     opterr = 1,             /* if error message should be printed */
        optind = 1,             /* index into parent argv vector */
        optopt,                 /* character checked for validity */
        optreset;               /* reset getopt */
char    *optarg;                /* argument associated with option */

#define BADCH   (int)'?'
#define BADARG  (int)':'
#define EMSG    ""

char *__progname=PACKAGE;

/*
 * getopt --
 *      Parse argc/argv argument vector.
 */
int getopt(int nargc, char * const *nargv, const char *ostr) {
    extern char *__progname;
    static char *place = EMSG;              /* option letter processing */
    char *oli;                              /* option letter list index */
    int ret;

    if(optreset || !*place) {              /* update scanning pointer */
        optreset = 0;
        if(optind >= nargc || *(place = nargv[optind]) != '-') {
            place = EMSG;
            return (-1);
        }
        if(place[1] && *++place == '-') {   /* found "--" */
            ++optind;
            place = EMSG;
            return (-1);
        }
    }

    /* option letter okay? */
    if((optopt = (int)*place++) == (int)':' ||
      !(oli = strchr(ostr, optopt))) {
        /*
        * if the user didn't specify '-' as an option,
        * assume it means -1.
        */
        if(optopt == (int)'-')
            return (-1);
        if(!*place)
            ++optind;
        if(opterr && *ostr != ':')
            (void)fprintf(stderr,
                "%s: illegal option -- %c\n", __progname, optopt);

        return (BADCH);
    }
    if(*++oli != ':') {                /* don't need argument */
        optarg = NULL;
        if(!*place)
            ++optind;
    }
    else {                              /* need an argument */
        if(*place)                     /* no white space */
            optarg = place;
        else if(nargc <= ++optind) {   /* no arg */
            place = EMSG;
            if(*ostr == ':')
                ret = BADARG;
            else
                ret = BADCH;

            if(opterr)
                (void)fprintf(stderr,
                  "%s: option requires an argument -- %c\n",
                  __progname, optopt);

            return (ret);
        }
        else                              /* white space */
            optarg = nargv[optind];

        place = EMSG;
        ++optind;
    }

    return (optopt);                       /* dump back option letter */
}
#else
#include <unistd.h>
#endif

extern char *optarg;
#ifndef _WIN32
int dcfd;
#ifdef BOTHER
typedef struct termios2 termiosx_t ;
#else
typedef struct termios termiosx_t;
#endif /* BOTHER */
termiosx_t oldtio;
#else
HANDLE hCommPort;
BOOL bDebugSocketStarted = FALSE;
#endif /* _WIN32 */

void cleanup(void) {
    if(!gdb_socket_started)
        return;

    gdb_socket_started = 0;

    // Send SIGTERM to the GDB Client, telling remote DC program has ended
    char gdb_buf[16];
    strcpy(gdb_buf, "+$X0f#ee\0");

#ifdef __MINGW32__
    send(socket_fd, gdb_buf, strlen(gdb_buf), 0);
    sleep(1);
    closesocket(socket_fd);
    closesocket(gdb_server_socket);
    WSACleanup();
#else
    write(socket_fd, gdb_buf, strlen(gdb_buf));
    sleep(1);
    close(socket_fd);
    close(gdb_server_socket);
#endif
}

#ifdef _WIN32
int serial_read(void *buffer, int count) {
    BOOL fSuccess;

    fSuccess = ReadFile(hCommPort, buffer, count, (DWORD *)&count, NULL);
    if(!fSuccess)
        return -1;

    return count;
}

int serial_write(void *buffer, int count) {
    BOOL fSuccess;

    fSuccess = WriteFile(hCommPort, buffer, count, (DWORD *)&count, NULL);
    if(!fSuccess)
        return -1;

    return count;
}

int serial_putc(char ch) {
    BOOL fSuccess;
    int count = 1;

    fSuccess = WriteFile(hCommPort, &ch, count, (DWORD *)&count, NULL);
    if(!fSuccess)
        return -1;

    return count;
}
#else
int serial_read(void *buffer, int count) {
    return read(dcfd,buffer,count);
}

int serial_write(void *buffer, int count) {
    return write(dcfd,buffer,count);
}

int serial_putc(char ch) {
    return write(dcfd,&ch,1);
}
#endif /* _WIN32 */

/* read count bytes from dc into buf */
void blread(void *buf, int count) {
    int retval;
    unsigned char *tmp = buf;

    while(count) {
        retval = serial_read(tmp, count);
        if(retval == -1)
            printf("blread: read error!\n");
        else {
            tmp += retval;
            count -= retval;
        }
    }
}

char serial_getc(void) {
    int retval;
    char tmp;

    retval = serial_read(&tmp, 1);
    if(retval == -1) {
        printf("serial_getc: read error!\n");
        tmp = 0x00;
    }

    return tmp;
}

/* send 4 bytes */
int send_uint(unsigned int value) {
    unsigned int tmp = value;

    /* send little-endian */
    serial_putc((char)(tmp & 0xFF));
    serial_putc((char)((tmp >> 0x08) & 0xFF));
    serial_putc((char)((tmp >> 0x10) & 0xFF));
    serial_putc((char)((tmp >> 0x18) & 0xFF));

    /* get little-endian */
    tmp =  ((unsigned int) (serial_getc() & 0xFF));
    tmp |= ((unsigned int) (serial_getc() & 0xFF) << 0x08);
    tmp |= ((unsigned int) (serial_getc() & 0xFF) << 0x10);
    tmp |= ((unsigned int) (serial_getc() & 0xFF) << 0x18);

    if(tmp != value)
        return 0;

    return 1;
}

/* receive 4 bytes */
unsigned int recv_uint(void) {
    unsigned int tmp;

    /* get little-endian */
    tmp =  ((unsigned int) (serial_getc() & 0xFF));
    tmp |= ((unsigned int) (serial_getc() & 0xFF) << 0x08);
    tmp |= ((unsigned int) (serial_getc() & 0xFF) << 0x10);
    tmp |= ((unsigned int) (serial_getc() & 0xFF) << 0x18);

    return (tmp);
}

/* receive total bytes from dc and store in data */
void recv_data(void *data, unsigned int total, unsigned int verbose) {
    unsigned char type, sum, ok;
    lzo_uint size, newsize;
    unsigned char *tmp;

    if(verbose) {
        printf("recv_data: ");
        fflush(stdout);
    }

    while(total) {
        blread(&type, 1);

        size = recv_uint();

        switch(type) {
            case 'U':       // uncompressed
                if(verbose) {
                    printf("U");
                    fflush(stdout);
                }
                blread(data, size);
                blread(&sum, 1);
                ok = 'G';
                serial_write(&ok, 1);
                total -= size;
                data += size;
                break;
            case 'C':       // compressed
                if(verbose) {
                    printf("C");
                    fflush(stdout);
                }
                tmp = malloc(size);
                blread(tmp, size);
                blread(&sum, 1);
                if(lzo1x_decompress(tmp, size, data, &newsize, 0) == LZO_E_OK) {
                    ok = 'G';
                    serial_write(&ok, 1);
                    total -= newsize;
                    data += newsize;
                } else {
                    ok = 'B';
                    serial_write(&ok, 1);
                    printf("\nrecv_data: decompression failed!\n");
                }
                free(tmp);
                break;
            default:
                break;
        }
    }

    if(verbose) {
        printf("\n");
        fflush(stdout);
    }
}

/* send size bytes to dc from addr */
void send_data(unsigned char *addr, unsigned int size, unsigned int verbose) {
    unsigned int i;
    unsigned char *location = (unsigned char *) addr;
    unsigned char sum = 0;
    unsigned char data;
    lzo_uint csize;
    unsigned int sendsize;
    unsigned char c;
    unsigned char *buffer;

    buffer = malloc(DCLOADBUFFER + DCLOADBUFFER / 64 + 16 + 3);

    if(verbose) {
        printf("send_data: ");
        fflush(stdout);
    }

    while(size) {
        if(size > DCLOADBUFFER)
            sendsize = DCLOADBUFFER;
        else
            sendsize = size;

        lzo1x_1_compress((unsigned char *)addr, sendsize, buffer, &csize, wrkmem);

        if(csize < sendsize) {
            // send compressed
            if(verbose) {
                printf("C");
                fflush(stdout);
            }
            c = 'C';
            serial_write(&c, 1);
            send_uint(csize);
            data = 'B';
            while(data != 'G') {
                location = buffer;
                serial_write(location, csize);
                sum = 0;
                for(i = 0; i < csize; i++) {
                    data = *(location++);
                    sum ^= data;
                }
                serial_write(&sum, 1);
                blread(&data, 1);
            }
        } else {
            // send uncompressed
            if(verbose) {
                printf("U");
                fflush(stdout);
            }
            c = 'U';
            serial_write(&c, 1);
            send_uint(sendsize);
            serial_write((unsigned char *)addr, sendsize);
            sum = 0;
            for (i = 0; i < sendsize; i++) {
                sum ^= ((unsigned char *)addr)[i];
            }
            serial_write(&sum, 1);
            blread(&data, 1);
        }

        size -= sendsize;
        addr += sendsize;
    }

    if(verbose) {
        printf("\n");
        fflush(stdout);
    }
}

#ifdef _WIN32
void output_error(void) {
    char *lpMsgBuf;

    FormatMessage(
    FORMAT_MESSAGE_ALLOCATE_BUFFER |
    FORMAT_MESSAGE_FROM_SYSTEM |
    FORMAT_MESSAGE_IGNORE_INSERTS,
    NULL,
    GetLastError(),
    MAKELANGID(LANG_NEUTRAL, SUBLANG_DEFAULT), // Default language
    (LPTSTR) &lpMsgBuf, 0, NULL // Process any inserts in lpMsgBuf.
    );
    printf("%s\n",(char *)lpMsgBuf);
    LocalFree((LPVOID) lpMsgBuf);
}
#endif

#ifndef _WIN32
void get_supported_speed (unsigned int *speed, speed_t *baudconst) {
    speed_t tmpbaud;
    unsigned int tmpspeed = *speed;

#ifdef BOTHER
    /*
       Use the BOTHER constant to enable custom baud rates.
       This allows specifying any arbitrary speed via the `c_ispeed` and `c_ospeed` fields
       in the extended termios2 structure (Linux-specific).
    */
    *baudconst = BOTHER;
#elif __APPLE__
    /*
       On macOS, set an initial baud rate (e.g., B115200) as a placeholder.
       The actual custom speed will be configured later using `ioctl(IOSSIOSPEED)`.
       This is required because macOS handles custom baud rates differently.
     */
    *baudconst = B115200;
#else
    for(tmpbaud = B0; tmpbaud == B0;) {
        switch(tmpspeed) {
#ifdef B1500000
        case 1500000:
            tmpbaud = B1500000;
            break;
#endif
#ifdef B500000
        case 500000:
            tmpbaud = B500000;
            break;
#endif
#ifdef B230400
        case 230400:
            tmpbaud = B230400;
            break;
#endif
#ifdef B115200
        case 115200:
            tmpbaud = B115200;
            break;
#endif
#ifdef B57600
        case 57600:
            tmpbaud = B57600;
            break;
#endif
        case 38400:
            tmpbaud = B38400;
            break;
        case 19200:
            tmpbaud = B19200;
            break;
        case 9600:
            tmpbaud = B9600;
            break;
        default:
            tmpspeed = (tmpspeed == INITIAL_SPEED ? 38400 : INITIAL_SPEED);
            break;
        }
    }
    *baudconst = tmpbaud;
    *speed = tmpspeed;
#endif /* BOTHER */
}

void tc_close (int fd) {
#ifndef BOTHER
    tcflush(fd, TCIOFLUSH);
#endif
    close(fd);
}

int tc_get_attr(int fd, termiosx_t *tio) {
#ifdef BOTHER
    return ioctl(fd, TCGETS2, tio);
#else
    return tcgetattr(fd, tio);
#endif
}

int tc_set_attr (int fd, termiosx_t *tio) {
#ifdef BOTHER
    return ioctl(fd, TCSETS2, tio);
#else
    tcflush(fd, TCIOFLUSH);
    return tcsetattr(fd, TCSANOW, tio);
#endif
}

void set_io_speed (unsigned int speed, speed_t baudconst) {
    termiosx_t newtio;

    tc_get_attr(dcfd, &oldtio); // save current serial port settings

    memset(&newtio, 0, sizeof(newtio)); // clear struct for new port settings
    newtio.c_cflag = CRTSCTS | CS8 | CLOCAL | CREAD;
    newtio.c_iflag = IGNPAR;
    newtio.c_oflag = 0;
    newtio.c_lflag = 0;
    newtio.c_cc[VTIME] = 0;     // inter-character timer unused
    newtio.c_cc[VMIN] = 1;      // blocking read until 1 character arrives

#ifdef BOTHER
    newtio.c_cflag |= BOTHER;
    newtio.c_ospeed = speed;
    newtio.c_cflag |= BOTHER << IBSHIFT;
    newtio.c_ispeed = speed;
#else
    cfsetispeed(&newtio, baudconst);
    cfsetospeed(&newtio, baudconst);
#endif

    if(tc_set_attr(dcfd, &newtio) < 0) {
        perror("tc_set_attr");
        printf("warning: your baud rate is likely set incorrectly\n");
    }

#ifdef __APPLE__
    if(ioctl(dcfd, IOSSIOSPEED, &speed) < 0) {
        perror("IOSSIOSPEED");
        printf("warning: your baud rate is likely set incorrectly\n");
    }
#endif
}
#endif /* #ifndef _WIN32 */

/* setup serial port */
int open_serial(const char *devicename, unsigned int speed, unsigned int *speedtest) {
    *speedtest = speed;
#ifndef _WIN32
    speed_t baudconst;
    unsigned int oldspeed;

    dcfd = open(devicename, O_RDWR | O_NOCTTY);
    if(dcfd < 0) {
        perror(devicename);
        exit(-1);
    }

    oldspeed = speed;
    get_supported_speed (&speed, &baudconst);
    if(speed != oldspeed) {
        printf("Unsupported baudrate (%d) - falling back to baudrate (%d)\n", oldspeed, speed);
        *speedtest = speed;
    }

    set_io_speed (speed, baudconst);

#else /* _WIN32 */
    BOOL fSuccess;
    COMMTIMEOUTS ctmoCommPort;
    DCB dcbCommPort;

    /* Setup the com port */
    hCommPort = CreateFile(devicename, GENERIC_READ | GENERIC_WRITE, 0,
               NULL, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, 0);

    if(hCommPort == INVALID_HANDLE_VALUE) {
        printf("*Error opening com port\n");
        output_error();
        return -1;
    }

    ctmoCommPort.ReadIntervalTimeout = MAXDWORD;
    ctmoCommPort.ReadTotalTimeoutMultiplier = MAXDWORD;
    ctmoCommPort.ReadTotalTimeoutConstant = MAXDWORD - 1;
    ctmoCommPort.WriteTotalTimeoutMultiplier = 0;
    ctmoCommPort.WriteTotalTimeoutConstant = 0;

    fSuccess = SetCommTimeouts(hCommPort, &ctmoCommPort);
    if(!fSuccess) {
        printf("*Error setting com port timeouts\n");
        output_error();
        return -1;
    }

    dcbCommPort.DCBlength = sizeof(DCB);

    fSuccess = GetCommState(hCommPort, &dcbCommPort);
    if(!fSuccess) {
        printf("*Error getting com port state\n");
        output_error();
        return -1;
    }

    dcbCommPort.BaudRate = speed;
    dcbCommPort.ByteSize = DATA_BITS;
    dcbCommPort.Parity = PARITY_SET;
    dcbCommPort.StopBits = STOP_BITS;
    dcbCommPort.fRtsControl = RTS_CONTROL_ENABLE;

    fSuccess = SetCommState(hCommPort, &dcbCommPort);
    if(!fSuccess) {
        printf("*Error setting com port state\n");
        output_error();
        return -1;
    }
#endif /* !_WIN32 */
    return 0;
}

/* prepare for program exit */
void finish_serial(void) {
#ifdef _WIN32
    FlushFileBuffers(hCommPort);
#else
    tc_set_attr(dcfd, &oldtio);
#endif
    cleanup();
}

/* close the host serial port */
void close_serial(void) {
#ifdef _WIN32
    FlushFileBuffers(hCommPort);
    CloseHandle(hCommPort);
#else
    tc_close(dcfd);
#endif
}

int speedhack = 0;
/* speedhack controls whether dcload will use
 * - N=13 (alternate, -3.0% error) instead of N=12 (normal, 4.3% error) for 115200
 * - N=6  (alternate, -2.8% error) instead of N=5 (normal, 11.5% error) for 230400
 */

/* use_extclk controls whether the DC's serial port will use an external clock */
int use_extclk = 0;

int change_speed(char *device_name, unsigned int speed) {
    unsigned char c;
    unsigned int dummy, rv = 0xdeadbeef;

    c = 'S';
    serial_write(&c, 1);
    blread(&c, 1);

    if(speedhack && (speed == 115200))
        send_uint(111607); /* get dcload to pick N=13 rather than N=12 */
    else if(speedhack && (speed == 230400))
        send_uint(223214); /* get dcload to pick N=6 rather than N=5 */
    else if(use_extclk)
        send_uint(0);
    else
        send_uint(speed);

    printf("Changing speed to %d bps... ", speed);
    close_serial();

    if(open_serial(device_name, speed, &dummy)<0)
        return 1;

    send_uint(rv);
    rv = recv_uint();
    printf("done\n");

    return 0;
}

int open_gdb_socket(int port) {
    struct sockaddr_in server_addr;

    server_addr.sin_family = AF_INET;
    server_addr.sin_port = htons(port);
    server_addr.sin_addr.s_addr = htonl(INADDR_LOOPBACK);

    gdb_server_socket = socket(PF_INET, SOCK_STREAM, IPPROTO_TCP);
#ifdef __MINGW32__
    if(gdb_server_socket == INVALID_SOCKET) {
#else
    if(gdb_server_socket < 0) {
#endif
        perror("error creating gdb server socket");
        return -1;
    }

    const int enable_reuse_addr = 1;

#if _WIN32
    /* For Windows this cast is necessary on modern GCC... */
    int checkopt = setsockopt(gdb_server_socket, SOL_SOCKET, SO_REUSEADDR,
                              (const char *) &enable_reuse_addr, sizeof(enable_reuse_addr));
#else
    /* ... but maybe it's necessary for other OS as well? */
    int checkopt = setsockopt(gdb_server_socket, SOL_SOCKET, SO_REUSEADDR,
                              &enable_reuse_addr, sizeof(enable_reuse_addr));
#endif

#ifdef __MINGW32__
    if(checkopt == SOCKET_ERROR) {
#else
    if(checkopt < 0) {
#endif
        perror( "warning: failed to set gdb socket options");
    }

    int checkbind = bind(gdb_server_socket, (struct sockaddr*)&server_addr, sizeof(server_addr));
#ifdef __MINGW32__
    if(checkbind == SOCKET_ERROR) {
#else
    if(checkbind < 0) {
#endif
        perror("error binding gdb server socket");
        return -1;
    }

    int checklisten = listen(gdb_server_socket, 0);
#ifdef __MINGW32__
    if(checklisten == SOCKET_ERROR) {
#else
    if(checklisten < 0) {
#endif
        perror("error listening to gdb server socket");
        return -1;
    }

    return 0;
}

void usage(void) {
    printf("\n%s %s by Andrew \"ADK\" Kieschnick\n\n", PACKAGE, VERSION);
    printf("-x <filename> Upload and execute <filename>\n");
    printf("-u <filename> Upload <filename>\n");
    printf("-d <filename> Download to <filename>\n");
    printf("-a <address>  Set address to <address> (default: 0x8c010000)\n");
    printf("-s <size>     Set size to <size>\n");
    printf("-t <device>   Use <device> to communicate with dc (default: %s)\n", SERIALDEVICE);
    printf("-b <baudrate> Use <baudrate> (default: %d)\n", DEFAULT_SPEED);
    printf("-e            Try alternate 115200/230400 (must also use -b 115200 or -b 230400)\n");
    printf("-E            Use an external clock for the DC's serial port\n");
    printf("-n            Do not attach console and fileserver\n");
    printf("-p            Use dumb terminal rather than console/fileserver\n");
    printf("-q            Do not clear screen before download\n");
#ifndef __MINGW32__
    printf("-c <path>     Chroot to <path> (must be super-user)\n");
#endif
    printf("-i <isofile>  Enable cdfs redirection using iso image <isofile>\n");
    printf("-g            Start a GDB server\n");
    printf("-v <groups>   Log fileserver requests to stderr, <groups> is a comma-separated\n");
    printf("              list such as open,delete (-v help lists all groups)\n");
    printf("-h            Usage information (you\'re looking at it)\n\n");
    cleanup();
}

/* Got to make sure WinSock is initalized */
#ifdef __MINGW32__
int start_ws(void) {
    WSADATA wsaData;
    int failed = 0;
    failed = WSAStartup(MAKEWORD(2,2), &wsaData);
    if(failed != NO_ERROR) {
        perror("WSAStartup");
        return 1;
    }

    return 0;
}
#endif

unsigned int upload(unsigned char *filename, unsigned int address) {
    int inputfd;
    int size = 0;
    unsigned char *inbuf;
    struct timeval starttime, endtime;
    unsigned char c;
    double stime, etime;

#ifdef WITH_BFD
    bfd *somebfd;
    int sectsize;
#else
    Elf *elf;
    Elf32_Ehdr *ehdr;
    Elf32_Shdr *shdr;
    Elf_Scn *section = NULL;
    Elf_Data *data;
    char *section_name;
    size_t index;
#endif

    lzo_init();

#ifdef WITH_BFD
    if((somebfd = bfd_openr(filename, 0))) { /* try bfd first */
        if(bfd_check_format(somebfd, bfd_object)) {
            asection *section;

            printf("File format is %s, ", somebfd->xvec->name);
            address = somebfd->start_address;
            size = 0;
            printf("start address is 0x%x\n", address);

            gettimeofday(&starttime, 0);

            for(section = somebfd->sections; section != NULL; section = section->next) {
                if((section->flags & SEC_HAS_CONTENTS) && (section->flags & SEC_LOAD)) {
                    sectsize = bfd_section_size(section);
                    printf("Section %s, ", section->name);
                    printf("lma 0x%x, ", section->lma);
                    printf("size %d\n", sectsize);
                    if(sectsize) {
                        size += sectsize;
                        inbuf = malloc(sectsize);
                        bfd_get_section_contents(somebfd, section, inbuf, 0, sectsize);

                        c = 'B';
                        serial_write(&c, 1);
                        blread(&c, 1);

                        send_uint(section->lma);
                        send_uint(sectsize);

                        send_data(inbuf, sectsize, 1);

                        free(inbuf);
                    }
                }
            }

            bfd_close(somebfd);
            goto done_transfer;
        }

        bfd_close(somebfd);
    }
#else /* !WITH_BFD -- use libelf */
    if(elf_version(EV_CURRENT) == EV_NONE) {
        fprintf(stderr, "ELF library initialization error: %s\n", elf_errmsg(-1));
        exit(-1);
    }

    if((inputfd = open((char *)filename, O_RDONLY | O_BINARY)) < 0) {
        perror((char *)filename);
        exit(-1);
    }

    if((elf = elf_begin(inputfd, ELF_C_READ, NULL)) == NULL) {
        fprintf(stderr, "Unable to open ELF file: %s\n", elf_errmsg(-1));
        exit(-1);
    }

    if(elf_kind(elf) == ELF_K_ELF) {
        if(!(ehdr = elf32_getehdr(elf))) {
            fprintf(stderr, "Unable to read ELF header: %s\n", elf_errmsg(-1));
            exit(-1);
        }

        address = ehdr->e_entry;
        printf("File format is ELF, start address is 0x%x\n", address);

        /* Retrieve the index of the ELF section containing the string table of
           section names */
        if(elf_getshdrstrndx(elf, &index)) {
            fprintf(stderr, "Unable to read section index: %s\n", elf_errmsg(-1));
            exit(-1);
        }

        gettimeofday(&starttime, 0);
        while((section = elf_nextscn(elf, section))) {
            if(!(shdr = elf32_getshdr(section))) {
                fprintf(stderr, "Unable to read section header: %s\n", elf_errmsg(-1));
                exit(-1);
            }

            if(!(section_name = elf_strptr(elf, index, shdr->sh_name))) {
                fprintf(stderr, "Unable to read section nam: %s\n", elf_errmsg(-1));
                exit(-1);
            }

            if(!shdr->sh_addr)
                continue;

            /* Check if there's some data to upload. */
            data = elf_getdata(section, NULL);
            if(!data->d_buf || !data->d_size)
                continue;

            printf("Section %s, lma 0x%x, size %d\n", section_name,
                   shdr->sh_addr, shdr->sh_size);
            size += shdr->sh_size;

            c = 'B';
            serial_write(&c, 1);
            blread(&c, 1);

            send_uint(shdr->sh_addr);
            send_uint(shdr->sh_size);

            do {
                send_data(data->d_buf, data->d_size, 1);
            } while((data = elf_getdata(section, data)));
        }

        elf_end(elf);
        close(inputfd);
        goto done_transfer;
     } else {
        elf_end(elf);
        close(inputfd);
    }
#endif /* WITH_BFD */
    /* if all else fails, send raw bin */
    printf("File format is raw binary, start address is 0x%x\n", address);
    inputfd = open((char *)filename, O_RDONLY | O_BINARY);

    if(inputfd < 0) {
        perror((char *)filename);
        exit(-1);
    }

    size = lseek(inputfd, 0, SEEK_END);
    lseek(inputfd, 0, SEEK_SET);

    inbuf = malloc(size);

    read(inputfd, inbuf, size);

    close(inputfd);

    gettimeofday(&starttime, 0);

    c = 'B';
    serial_write(&c, 1);
    blread(&c, 1);

    send_uint(address);
    send_uint(size);

    send_data(inbuf, size, 1);

done_transfer:
    gettimeofday(&endtime, 0);

    stime = starttime.tv_sec + starttime.tv_usec / 1000000.0;
    etime = endtime.tv_sec + endtime.tv_usec / 1000000.0;

    printf("effective: %.2f bytes / sec\n", (double) size / (etime - stime));
    printf("%.2f seconds to transfer %d bytes\n", (etime - stime), size);
    fflush(stdout);

    return address;
}

void download(unsigned char *filename, unsigned int address,
          unsigned int size, unsigned int quiet) {
    int outputfd;

    unsigned char c;
    unsigned int wrkmem = 0x8cff0000;
    unsigned char *data;
    struct timeval starttime, endtime;
    double stime, etime;

    outputfd = open((char *)filename, O_WRONLY | O_CREAT | O_TRUNC | O_BINARY, 0644);

    if(outputfd < 0) {
        perror((char *)filename);
        exit(-1);
    }

    data = malloc(size);

    if(!quiet)
        serial_write("F", 1);
    else
        serial_write("G", 1);

    serial_read(&c, 1);
    send_uint(address);
    send_uint(size);
    send_uint(wrkmem);
    gettimeofday(&starttime, 0);
    recv_data(data, size, 1);
    gettimeofday(&endtime, 0);

    printf("Received %d bytes\n", size);

    stime = starttime.tv_sec + starttime.tv_usec / 1000000.0;
    etime = endtime.tv_sec + endtime.tv_usec / 1000000.0;

    printf("effective: %.2f bytes / sec\n", (double) size / (etime - stime));
    printf("%.2f seconds to transfer %d bytes\n", (etime - stime), size);
    fflush(stdout);

    write(outputfd, data, size);

    close(outputfd);
}

void execute(unsigned int address, unsigned int console) {
    unsigned char c;

    printf("Sending execute command (0x%x, console=%d)...", address, console);

    serial_write("A", 1);
    serial_read(&c, 1);

    send_uint(address);
    send_uint(console);

    printf("executing\n");
}

void do_console(unsigned char *path, unsigned char *isofile) {
    unsigned char command;
    int isofd;

    if(isofile) {
        isofd = open((char *)isofile, O_RDONLY | O_BINARY);
        if(isofd < 0)
            perror((char *)isofile);
    }

#ifndef __MINGW32__
    if(path)
        if(chroot((char *)path))
            perror((char *)path);
#endif

    while(1) {
        fflush(stdout);
        serial_read(&command, 1);

        switch(command) {
            case 0:
                finish_serial();
                exit(0);
                break;
            case 1:
                dc_fstat();
                break;
            case 2:
                dc_write();
                break;
            case 3:
                dc_read();
                break;
            case 4:
                dc_open();
                break;
            case 5:
                dc_close();
                break;
            case 6:
                dc_creat();
                break;
            case 7:
                dc_link();
                break;
            case 8:
                dc_unlink();
                break;
            case 9:
                dc_chdir();
                break;
            case 10:
                dc_chmod();
                break;
            case 11:
                dc_lseek();
                break;
            case 12:
                dc_time();
                break;
            case 13:
                dc_stat();
                break;
            case 14:
                dc_utime();
                break;
            case 15:
                printf("command 15 should not happen... (but it did)\n");
                break;
            case 16:
                dc_opendir();
                break;
            case 17:
                dc_closedir();
                break;
            case 18:
                dc_readdir();
                break;
            case 19:
                dc_cdfs_redir_read_sectors(isofd);
                break;
            case 20:
                dc_gdbpacket();
                break;
            case 21:
                dc_rewinddir();
                break;
            case 22:
                dc_exit();
                break;
            default:
                printf("Unimplemented command (%d) \n", command);
                printf("Assuming program has exited, or something...\n");
                finish_serial();
                exit(-1);
                break;
        }
    }

    if(isofd)
        close(isofd);
}

/* dumb terminal mode
 * for programs that don't use dcload I/O functions
 * FIXME: should allow setting a different baud rate from what dcload uses
 * FIXME: should allow input
 */

void do_dumbterm(void) {
    unsigned char c;

    printf("\nDumb terminal mode isn't implemented, so you get this half-assed one.\n\n");

    fflush(stdout);

    while(1) {
        blread(&c, 1);
        printf("%c", c);
        fflush(stdout);
    }
}

#ifdef __MINGW32__
#define AVAILABLE_OPTIONS       "x:u:d:a:s:t:b:i:v:npqheEg"
#else
#define AVAILABLE_OPTIONS       "x:u:d:a:s:t:b:c:i:v:npqheEg"
#endif

int main(int argc, char *argv[]) {
    unsigned int address = 0x8c010000;
    unsigned int size = 0;
    unsigned char *filename = 0;
    unsigned char *path = 0;
    unsigned int console = 1;
    unsigned int dumbterm = 0;
    unsigned int quiet = 0;
    unsigned char command = 0;
    unsigned int dummy, speed = DEFAULT_SPEED;
    char *device_name = SERIALDEVICE;
    unsigned int cdfs_redir = 0;
    unsigned char *isofile = 0;
    int someopt;

    if (argc < 2) {
        usage();
        exit(-1);
    }
    someopt = getopt(argc, argv, AVAILABLE_OPTIONS);
    while(someopt > 0) {
        switch(someopt) {
            case 'x':
                if(command) {
                    printf("You can only specify one of -x, -u, and -d\n");
                    exit(-1);
                }
                command = 'x';
                filename = malloc(strlen(optarg) + 1);
                strcpy((char *)filename, optarg);
                break;
            case 'u':
                if(command) {
                    printf("You can only specify one of -x, -u, and -d\n");
                    exit(-1);
                }
                command = 'u';
                filename = malloc(strlen(optarg) + 1);
                strcpy((char *)filename, optarg);
                break;
            case 'd':
                if(command) {
                    printf("You can only specify one of -x, -u, and -d\n");
                    exit(-1);
                }
                command = 'd';
                filename = malloc(strlen(optarg) + 1);
                strcpy((char *)filename, optarg);
                break;
#ifndef __MINGW32__
            case 'c':
                path = malloc(strlen(optarg) + 1);
                strcpy((char *)path, optarg);
                break;
#endif
            case 'i':
                cdfs_redir = 1;
                isofile = malloc(strlen(optarg) + 1);
                strcpy((char *)isofile, optarg);
                break;
            case 'a':
                address = strtoul(optarg, NULL, 0);
                break;
            case 's':
                size = strtoul(optarg, NULL, 0);
                break;
            case 't':
                device_name = malloc(strlen(optarg) + 1);
                strcpy(device_name, optarg);
                break;
            case 'b':
                speed = strtoul(optarg, NULL, 0);
                break;
            case 'n':
                console = 0;
                break;
            case 'p':
                console = 0;
                dumbterm = 1;
                break;
            case 'q':
                quiet = 1;
                break;
            case 'h':
                usage();
                exit(0);
                break;
            case 'e':
                speedhack = 1;
                break;
            case 'E':
                use_extclk = 1;
                break;
            case 'g':
                printf("Starting a GDB server on port 2159\n");
#ifdef __MINGW32__
                if(start_ws())
                    return -1;
#endif
                open_gdb_socket(2159);
                gdb_socket_started = 1;
                break;
            case 'v':
                if(!strcmp(optarg, "help")) {
                    help_log_groups();
                    cleanup();
                    exit(0);
                }
                if(parse_log_groups(optarg)) {
                    help_log_groups();
                    cleanup();
                    exit(-1);
                }
                break;
            default:
                break;
        }

        someopt = getopt(argc, argv, AVAILABLE_OPTIONS);
    }

    if((command == 'x') || (command == 'u')) {
        struct stat statbuf;
        if(stat((char *)filename, &statbuf)) {
            perror((char *)filename);
            exit(-1);
        }
    }

    if(console)
        printf("Console enabled\n");

    if(dumbterm)
        printf("Dumb terminal enabled\n");

    if(quiet)
        printf("Quiet download\n");

#ifndef __MINGW32__
    if(path)
        printf("Chroot enabled\n");
#endif

    if(cdfs_redir)
        printf("Cdfs redirection enabled\n");

    if(speedhack && (speed == 115200 || speed == 230400))
        printf("Alternate 115200/230400 enabled\n");

    if(use_extclk)
        printf("External clock usage enabled\n");

    if(enabled_log_groups)
        printf("Fileserver request logging enabled\n");

#ifndef __APPLE__
    /* test for reasonable baud - this is for POSIX systems */
    if(speed != INITIAL_SPEED) {
        if(open_serial(device_name, speed, &speed)<0)
            return 1;
        close_serial();
    }
#endif
  
    if(open_serial(device_name, INITIAL_SPEED, &dummy)<0)
        return 1;

    if(speed != INITIAL_SPEED)
        change_speed(device_name, speed);

    switch(command) {
        case 'x':
            if(cdfs_redir) {
                unsigned char c;
                c = 'H';
                serial_write(&c, 1);
                blread(&c, 1);
            }
            printf("Upload <%s>\n", filename);
            address = upload(filename, address);
            printf("Executing at <0x%x>\n", address);
            execute(address, console);
            if(console)
                do_console(path, isofile);
            else if(dumbterm)
                do_dumbterm();
            break;
        case 'u':
            printf("Upload <%s> at <0x%x>\n", filename, address);
            upload(filename, address);
            change_speed(device_name, INITIAL_SPEED);
            break;
        case 'd':
            if(!size) {
                printf("You must specify a size (-s <size>) with download (-d <filename>)\n");
                cleanup();
                exit(-1);
            }
            printf("Download %d bytes at <0x%x> to <%s>\n", size, address,
                filename);
            download(filename, address, size, quiet);
            change_speed(device_name, INITIAL_SPEED);
            break;
        default:
            if(dumbterm)
                do_dumbterm();
            else
                usage();
	    	exit(-1);
            break;
    }

    cleanup();
    exit(0);
}
