#ifndef __EVENT_PORT_H_
#define __EVENT_PORT_H_

#include "n_tcp.h"
#include "u_single.h"
#include "u_thread.h"
#include <queue>
#include <chrono>
#include <thread>
namespace network {

using namespace network;
using namespace std;

typedef struct node_ {
	int code;
	int size;
	unsigned short type;
	unsigned short id;
	unsigned short time;
	unsigned short crc;
	char *buf;
} node;

class Exception{
public:
	virtual ~Exception();
	int Init(int port,const char* ip);
	void Send(unsigned short type,unsigned short id, const char *buf,int size);
	bool IsConnected();
	void Disconnect();
	void Deinit();
	void SetSSD_Msg(int ssd_size, int ssd_vid);
	void SendSSDMsg();
private:
	queue<node>Message_Que;
	TcpSocket *exc_client_;
	TcpSocket *server_;
	Mutex mutex_;
	Thread exceptionthread_;
	ThreadCond cond_;
	int ssd_size_ = 0;
	int ssd_vid_ = 0;
	bool connected_;
    const char * ip_;
	int port_;
	bool kill_client_;
	void SendException(Thread *thread);
	DECLARE_SINGLETON(Exception);
};

} //namespace network

#define SEND_EVENT(TYPE, ID,fmt,...) \
	do{SendEvent(TYPE,ID,"[%s:%d:] " fmt "\n", __func__, __LINE__, ##__VA_ARGS__);}while(0)

void SendEvent(int type, int id,const char *format, ...);

namespace event{

enum {
	EVENT_IFNO = 0, // 提示
	EVENT_WARN,     // 注意
	EVENT_ERROR,    // 错误
	EVENT_PANIC,    // 严重错误
};
enum{
	/* system init */
	OPEN_DMA_ERROR 		= 0x0101,
	NVME_READ_ERROR 	= 0x0102,
	NVME_WRITE_ERROR 	= 0x0103,
	SPAPE_FULL 			= 0x0104,
	RESERVED_MEM_ERROR 	= 0x0105,
	SSD_MASSGE 			= 0x0106,

	/* file */
	XML_NO_FOUND = 0x0201,
	INI_NO_FOUND = 0x0202,
	/* 运行状态 */
	LOSE_DMA_FREAM = 0x0401,
	CHANNEL_SEND_BYTE = 0x0402,
	FORMAT_RATE = 0x403,
};

} // namespace event

#endif /* __EVENT_PORT_H_ */
