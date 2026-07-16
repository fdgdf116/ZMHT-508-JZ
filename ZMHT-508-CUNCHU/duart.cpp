/*
 * duart.cpp
 *
 *  Created on: 2020年12月3日
 *      Author: Administrator
 */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <stdint.h>
#include <unistd.h>
#include <errno.h>
#include <pthread.h>
#include <semaphore.h>
#include <time.h>
#include <sys/time.h>
#include <unistd.h>
#include <fcntl.h>
#include <time.h>
#include <sys/mman.h>
#include <sys/types.h>
#include <sys/stat.h>
#include <sys/ioctl.h>
#include <sys/time.h>
#include <termios.h>
//#define DEBUG
#include "common.h"
#include "logger.h"
#include "duart.h"

#define UARTLITE_READ_ID 0x11
#define UARTLITE_WRITE_ID 0x10

#define UARTLITE_READ_LEN 6
#define UARTLITE_WRITE_LEN 10

struct uart_param_t{
	/* Bauds: 9600, 19200, 57600, 115200, etc */
	int baud;
	/* Data bit */
	unsigned char data_bit;
	/* Stop bit */
	unsigned char stop_bit;
	/* Parity: "even", "odd", "none" */
	const char *parity;
};
static int uart_connect(struct uart_param_t *uart_param, const char fd)
{
	struct termios tios;
	speed_t speed;
	//int fd;

	/* The O_NOCTTY flag tells UNIX that this program doesn't want
	   to be the "controlling terminal" for that port. If you
	   don't specify this then any input (such as keyboard abort
	   signals and so forth) will affect your process

	   Timeouts are ignored in canonical input mode or when the
	   NDELAY option is set on the file via open or fcntl */
//	fd = open(device, O_RDWR | O_NOCTTY | O_NDELAY);
//	if (fd < 0) {
//			perror("open");
//			printf("ERROR Can't open the device %s (errno %d)\n",
//					device, errno);
//			return -1;
//	}

	/* Save */
//	tcgetattr(fd, &(uart_param->old_tios));

	memset(&tios, 0, sizeof(struct termios));

	/* C_ISPEED     Input baud (new interface)
	   C_OSPEED     Output baud (new interface)
	*/
	switch (uart_param->baud) {
	case 110:
			speed = B110;
			break;
	case 300:
			speed = B300;
			break;
	case 600:
			speed = B600;
			break;
	case 1200:
			speed = B1200;
			break;
	case 2400:
			speed = B2400;
			break;
	case 4800:
			speed = B4800;
			break;
	case 9600:
			speed = B9600;
			break;
	case 19200:
			speed = B19200;
			break;
	case 38400:
			speed = B38400;
			break;
	case 57600:
			speed = B57600;
			break;
	case 1000000:
			speed = B1000000;
			break;
	case 115200:
			speed = B115200;
			break;
	case 230400:
			speed = B230400;
			break;
	case 460800:
			speed = B460800;
			break;
	case 921600:
			speed = B921600;
			break;

	case 1500000:
			speed = B1500000;
			break;

	case 1152000:
			speed = B1152000;
			break;
	default:
			speed = B9600;
			printf("WARNING Unknown baud rate %d (B9600 used)\n",
				   uart_param->baud);
	}

	/* Set the baud rate */
	if ((cfsetispeed(&tios, speed) < 0) ||
		(cfsetospeed(&tios, speed) < 0)) {
			perror("cfsetispeed/cfsetospeed\n");
			return -1;
	}

	/* C_CFLAG      Control options
	   CLOCAL       Local line - do not change "owner" of port
	   CREAD        Enable receiver
	*/
	tios.c_cflag |= (CREAD | CLOCAL);
	/* CSIZE, HUPCL, CRTSCTS (hardware flow control) */

	/* Set data bits (5, 6, 7, 8 bits)
	   CSIZE        Bit mask for data bits
	*/
	tios.c_cflag &= ~CSIZE;
	switch (uart_param->data_bit) {
	case 5:
			tios.c_cflag |= CS5;
			break;
	case 6:
			tios.c_cflag |= CS6;
			break;
	case 7:
			tios.c_cflag |= CS7;
			break;
	case 8:
	default:
			tios.c_cflag |= CS8;
			break;
	}

	/* Stop bit (1 or 2) */
	if (uart_param->stop_bit == 1)
			tios.c_cflag &=~ CSTOPB;
	else /* 2 */
			tios.c_cflag |= CSTOPB;

	/* PARENB       Enable parity bit
	   PARODD       Use odd parity instead of even */
	if (strncmp(uart_param->parity, "none", 4) == 0) {
			tios.c_cflag &=~ PARENB;
	} else if (strncmp(uart_param->parity, "even", 4) == 0) {
			tios.c_cflag |= PARENB;
			tios.c_cflag &=~ PARODD;
	} else {
			/* odd */
			tios.c_cflag |= PARENB;
			tios.c_cflag |= PARODD;
	}

	/* Read the man page of termios if you need more information. */

	/* This field isn't used on POSIX systems
	   tios.c_line = 0;
	*/

	/* C_LFLAG      Line options

	   ISIG Enable SIGINTR, SIGSUSP, SIGDSUSP, and SIGQUIT signals
	   ICANON       Enable canonical input (else raw)
	   XCASE        Map uppercase \lowercase (obsolete)
	   ECHO Enable echoing of input characters
	   ECHOE        Echo erase character as BS-SP-BS
	   ECHOK        Echo NL after kill character
	   ECHONL       Echo NL
	   NOFLSH       Disable flushing of input buffers after
	   interrupt or quit characters
	   IEXTEN       Enable extended functions
	   ECHOCTL      Echo control characters as ^char and delete as ~?
	   ECHOPRT      Echo erased character as character erased
	   ECHOKE       BS-SP-BS entire line on line kill
	   FLUSHO       Output being flushed
	   PENDIN       Retype pending input at next read or input char
	   TOSTOP       Send SIGTTOU for background output

	   Canonical input is line-oriented. Input characters are put
	   into a buffer which can be edited interactively by the user
	   until a CR (carriage return) or LF (line feed) character is
	   received.

	   Raw input is unprocessed. Input characters are passed
	   through exactly as they are received, when they are
	   received. Generally you'll deselect the ICANON, ECHO,
	   ECHOE, and ISIG options when using raw input
	*/

	/* Raw input */
	tios.c_lflag &= ~(ICANON | ECHO | ECHOE | ISIG);

	/* C_IFLAG      Input options

	   Constant     Description
	   INPCK        Enable parity check
	   IGNPAR       Ignore parity errors
	   PARMRK       Mark parity errors
	   ISTRIP       Strip parity bits
	   IXON Enable software flow control (outgoing)
	   IXOFF        Enable software flow control (incoming)
	   IXANY        Allow any character to start flow again
	   IGNBRK       Ignore break condition
	   BRKINT       Send a SIGINT when a break condition is detected
	   INLCR        Map NL to CR
	   IGNCR        Ignore CR
	   ICRNL        Map CR to NL
	   IUCLC        Map uppercase to lowercase
	   IMAXBEL      Echo BEL on input line too long
	*/
	if (strncmp(uart_param->parity, "none", 4) == 0) {
			tios.c_iflag &= ~INPCK;
	} else {
			tios.c_iflag |= INPCK;
	}

	/* Software flow control is disabled */
	tios.c_iflag &= ~(IXON | IXOFF | IXANY);

	/* C_OFLAG      Output options
	   OPOST        Postprocess output (not set = raw output)
	   ONLCR        Map NL to CR-NL

	   ONCLR ant others needs OPOST to be enabled
	*/

	/* Raw ouput */
	tios.c_oflag &=~ OPOST;

	/* C_CC         Control characters
	   VMIN         Minimum number of characters to read
	   VTIME        Time to wait for data (tenths of seconds)

	   UNIX serial interface drivers provide the ability to
	   specify character and packet timeouts. Two elements of the
	   c_cc array are used for timeouts: VMIN and VTIME. Timeouts
	   are ignored in canonical input mode or when the NDELAY
	   option is set on the file via open or fcntl.

	   VMIN specifies the minimum number of characters to read. If
	   it is set to 0, then the VTIME value specifies the time to
	   wait for every character read. Note that this does not mean
	   that a read call for N bytes will wait for N characters to
	   come in. Rather, the timeout will apply to the first
	   character and the read call will return the number of
	   characters immediately available (up to the number you
	   request).

	   If VMIN is non-zero, VTIME specifies the time to wait for
	   the first character read. If a character is read within the
	   time given, any read will block (wait) until all VMIN
	   characters are read. That is, once the first character is
	   read, the serial interface driver expects to receive an
	   entire packet of characters (VMIN bytes total). If no
	   character is read within the time allowed, then the call to
	   read returns 0. This method allows you to tell the serial
	   driver you need exactly N bytes and any read call will
	   return 0 or N bytes. However, the timeout only applies to
	   the first character read, so if for some reason the driver
	   misses one character inside the N byte packet then the read
	   call could block forever waiting for additional input
	   characters.

	   VTIME specifies the amount of time to wait for incoming
	   characters in tenths of seconds. If VTIME is set to 0 (the
	   default), reads will block (wait) indefinitely unless the
	   NDELAY option is set on the port with open or fcntl.
	*/
	/* Unused because we use open with the NDELAY option */
	tios.c_cc[VMIN] = 0;
	tios.c_cc[VTIME] = 0;

	if (tcsetattr(fd, TCSANOW, &tios) < 0) {
			perror("tcsetattr\n");
			return -1;
	}

	return 0;
}

namespace hardware {
int Duart::Init(unsigned int baud){
	struct uart_param_t uart_param;
	int ret = 0;


	memset(&uart_param, 0, sizeof(uart_param));
    uart_param.baud = baud; //115200, 921600
    uart_param.parity = "none";
    uart_param.data_bit = 8;
    uart_param.stop_bit = 1;

    ret = uart_connect(&uart_param, fd_);
    if(ret < 0)
    {
		printf("ERROR uart_connect errno %d \n",ret);
    }

    //recv_thread_ = new std::thread(&Duart::RecvLoop, this);
	return 0;
}


Duart::Duart(int index) : index_(index){
	// TODO Auto-generated constructor stub
	char uart_name[100];
	sprintf(uart_name, "/dev/ttyUL%d", index);
	LOG_WARN("","new %s",uart_name);
	fd_ = open(uart_name, O_RDWR | O_NOCTTY | O_NDELAY);
	if (fd_ < 0) {
			printf("ERROR Can't open the device %s (errno %d)\n",uart_name, fd_);
	}

	ringbuf_ = new RingBuf<char>(1024);
	recv_thread_ = nullptr;
}



Duart::~Duart() {
	interrupt_ = true;

	if(recv_thread_)
		recv_thread_->join();

	recv_thread_ = nullptr;

	if(ringbuf_){
		delete ringbuf_;
		ringbuf_ = nullptr;
	}
	// TODO Auto-generated destructor stub
}
int Duart::SelectData(int timeout_ms){
	fd_set fdset;
	int fd_max = 0;
	struct timeval timeout;
	int ret = -1;

	while(1){
		FD_ZERO(&fdset);
		FD_ZERO(&fdset);
		FD_SET(fd_, &fdset);
		fd_max = fd_ +1;

	    timeout.tv_sec= 0;
	    timeout.tv_usec = timeout_ms*1000;

		int ret = select(fd_max,&fdset,NULL,NULL,&timeout);
		if(ret == 0)
		{
//			LOG_DEBUG("","select time");
			return 0;
		} else if(ret > 0) {
//			LOG_DEBUG("","select ok");
			return 1;
		}
	}
}

int Duart::Write_SelectData(int timeout_ms){
	fd_set fdset;
	int fd_max = 0;
	struct timeval timeout;
	int ret = -1;

	while(1){
		FD_ZERO(&fdset);
		FD_ZERO(&fdset);
		FD_SET(fd_, &fdset);
		fd_max = fd_ +1;

	    timeout.tv_sec= 0;
	    timeout.tv_usec = timeout_ms*1000;

		int ret = select(fd_max,NULL,&fdset,NULL,&timeout);
		if(ret == 0)
		{
//			LOG_DEBUG("","select time");
			return 0;
		} else if(ret > 0) {
//			LOG_DEBUG("","select ok");
			return 1;
		}
	}
}

//读出来的长度<= length
int Duart::ReadNoBlock(char* output_buf, int length){
	int ret = 0;
	int read_count = 0;
	if(ringbuf_->ValidSize() < length){
		return 0;
	}

	if(output_buf){
		ringbuf_->Get(output_buf,length);
#ifdef DEBUG
		return length;
#endif
	}

	return FAIL;
}

int Duart::PeekBuffer(char* buffer, int length){
	int real_length = length;
	if(ringbuf_->ValidSize() < length){
		real_length = ringbuf_->ValidSize();
	}

	return ringbuf_->Peek(buffer, real_length);
}

int Duart::ReadWithBlock(char* output_buf, int length){
	int ret;
	int count = 0;
#if 0			//fifo mode
	//单线程访问fifo，不需要加锁

	LOG_DEBUG("","%d %d", fifo_.size(), length);

	if(fifo_.size() >= length){
		for(int i=0; i< length; i++){
			*output_buf++ = fifo_.front();
			fifo_.pop_front();
		}
		return length;
	}
	else{
		count = fifo_.size();
		int time_out = 4;
		while(1){
			ret = SelectData(500);
			if(ret > 0)
			{
				char value_c = 0;
				ret = read(fd_,&value_c, sizeof(char));
				if(ret != sizeof(char))
				{
					continue;//驱动中没有数据时，返回0;有数据时返回1;
				}
				LOG_DEBUG(""," %02x ", value_c);
				fifo_.push_back(value_c);
				count++;
				if(count==length)
				{
					for(int i=0; i< length; i++){
						*output_buf++ = fifo_.front();
						fifo_.pop_front();
					}
					return length;
				}
			}
		}//while
	}
#else
	while(1){
		ret = SelectData(500);
		if(ret > 0)
		{
			ret = read(fd_,output_buf+count, sizeof(char));
			if(ret != sizeof(char))
			{
				LOG_ERROR("","read %d data error\n", length);
				return -1;
			}
			count++;
			if(count==length)
			{
				break;
				return 1;
			}
		} else {
			LOG_DEBUG("","Read data timeout \n");
			sleep(1);
		}
	}
#endif

	return 0;
}

int Duart::WriteNoBlock(char* input_buf, int length){
	int ret;
	ret = write(fd_, input_buf, length);
	LOG_DEBUG("","send %d chars to uart[%d]", length, index_);
#ifdef DEBUG
	for(int i = 0; i < length; i++){
		printf("%02x ", input_buf[i]);
	}
#endif

	if(ret != length)
	{
		printf(" [%s-%d]write %d data error!return :%d\n", __func__, __LINE__, length,ret);
		close(fd_);
		return -1;
	}
	return 0;
}

void Duart::RecvLoop(){
	char value_c = 0;
	int ret =0;
	interrupt_ = false;
	ringbuf_->Reset();
	while(!interrupt_){
		ret = SelectData(500);
		if(ret > 0)
		{
			ret = read(fd_,&value_c, sizeof(char));
			if(ret != sizeof(char))
			{
				continue;//驱动中没有数据时，返回0;有数据时返回1;
			}
			LOG_WARN(""," %02x ", value_c);
			ringbuf_->Put(&value_c, sizeof(char));
		}
	}//while
}

void Duart::write_pkg_data(char* buf, char ID, int addr, int val)
{
	char data_len = 4;
	buf[0] = ID;
	buf[1] = data_len;


	buf[2] = (addr >> 24) & 0xff;
	buf[3] = (addr >> 16) & 0xff;
	buf[4] = (addr >> 8) & 0xff;
	buf[5] = (addr) & 0xff;

	buf[9] = (val >> 24) & 0xff;
	buf[8] = (val >> 16) & 0xff;
	buf[7] = (val >> 8) & 0xff;
	buf[6] = (val) & 0xff;
}

int Duart::Write_Reg(int addr,int val)
{
	char writebuf[100];

	write_pkg_data(writebuf,UARTLITE_WRITE_ID, addr, val);
	return WriteNoBlock(writebuf,UARTLITE_WRITE_LEN);
}

int Duart::Read_Reg(int addr)
{
	int ret = 0;
	char readbuf[100];
	char writebuf[100];
	int val;
	write_pkg_data(writebuf,UARTLITE_READ_ID, addr, 0);
	ret = WriteNoBlock(writebuf,UARTLITE_READ_LEN);
	if(ret < 0)
	{
		return ret;
	}

	ret = ReadWithBlock(readbuf,4);
	if(ret < 0)
	{
		return ret;
	}
	val = readbuf[3] << 24 | readbuf[2] << 16 | readbuf[1] << 8 | readbuf[0];
	printf("0x%x\n", val);
	return val;
}

} /* namespace hardware */


//#define uart_data_len    20
//int main()
//{
//	int index = 0;
//	int ret = 0;
//	char send_buf[uart_data_len] = {0};
//	char recv_buf[uart_data_len] = {0};
//
//	hardware::Duart* ttyUL0 = new hardware::Duart(0);
//	hardware::Duart* ttyUL1 = new hardware::Duart(1);
//
//	ttyUL0->Init(115200);
//	ttyUL1->Init(115200);
//
//	for(index = 0; index < uart_data_len; index++)
//	{
//		send_buf[index] = index;
//		recv_buf[index] = 0;
//	}
//	for(index = 0; index < uart_data_len; index++)
//	{
//		printf("-0-recv_buf[%d]:%d\n", index, recv_buf[index]);
//	}
//	ttyUL0->WriteNoBlock(send_buf, uart_data_len);
//
//	ttyUL1->ReadWithBlock(recv_buf, uart_data_len);
//
//	for(index = 0; index < uart_data_len; index++)
//	{
//		printf("-1-recv_buf[%d]:%d\n", index, recv_buf[index]);
//	}
//
//	return 0;
//}
