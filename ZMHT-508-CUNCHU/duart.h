/*
 * duart.h
 *
 *  Created on: 2020年12月3日
 *      Author: Administrator
 */

#ifndef SRC_HARDWARE_DUART_H_
#define SRC_HARDWARE_DUART_H_
#include <deque>
#include <thread>
#include <atomic>
#include "ringbuf.h"
namespace hardware {

class Duart {

public:

	Duart(int index);
	virtual ~Duart();

	int Init(unsigned int baud);
	int SelectData(int timeout_ms);
	int Write_SelectData(int timeout_ms);
	int ReadNoBlock(char* output_buf, int length);
	int ReadWithBlock(char* output_buf, int length);
	int PeekBuffer(char* buffer, int length);
	int WriteNoBlock(char* input_buf, int length);
	void write_pkg_data(char* buf, char ID, int addr, int val);
	int Write_Reg(int addr,int val);
	int Read_Reg(int addr);

private:
	int index_;
	int fd_;
	RingBuf<char> *ringbuf_;
//	std::deque<char> fifo_; // 这里用RingBuf 更好， 单生产者，单消费者，可以无锁
	std::thread* recv_thread_;
	std::atomic<bool> interrupt_;

	void RecvLoop();


};

} /* namespace hardware */

#endif /* SRC_HARDWARE_DUART_H_ */
