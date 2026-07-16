#include "n_event.h"
#include "logger.h"
#include <iostream>
#include <fstream>
#include <stdarg.h>

void SendEvent(int type, int id, const char *format, ...) {
	if(format == NULL)
		network::Exception::GetInstance()->Send((unsigned short)type,id,NULL,0);
	else {
        char buf[512];
        va_list ap;
        va_start(ap, format);
        vsprintf(buf, format, ap);
        LOG_WARN("","%s",buf);
        network::Exception::GetInstance()->Send((unsigned short)type,id,buf,strnlen(buf,512)+1);
        va_end(ap);
	}
}

namespace network {
using namespace event;

#define MESSAGE_HEADER 16
#define EVENT_CODE 0x06CCF0FF

Exception::Exception() {
	cond_.Init();   // sem_init();
	mutex_.Init();
	connected_ = false;
	port_ = 0;
	ip_ = nullptr;
	server_ = nullptr;
	exc_client_ = nullptr;
	printf("enter event port!!!!!!!!!!!!!!!!!!!\n");
}

Exception::~Exception() {
	/*if(NULL != exc_client_) { delete exc_client_; exc_client_=nullptr; }*/
}

int Exception::Init(int port,const char* ip) {
	LOG_WARN("","event port init start !");
	bool ret = false;
	port_ = port;
	ip_ = ip;
    if(server_)return 0;
	server_ = new TcpSocket();
    if(ip_ == nullptr) {
        ret = server_->CreateServer(port_);
    } else {
        ret = server_->CreateServer(port_,ip_);
    }
    if( ret ) {
		LOG_ERROR("","create event server socket fail ret = %d!!!!!!", ret);
		return FAIL;
	}
    LOG_WARN("","create event server success......port:%d",port_);

	return exceptionthread_.Run(&Exception::SendException, this);
}

void Exception::Disconnect() {
	LOG_WARN("","Exception::Disconnect");
	exceptionthread_.Interrupt();
	exc_client_->Close();connected_=false;
	sleep(1);
	exceptionthread_.Kill();
}

void Exception::Deinit() {
	LOG_WARN("","Exception::Deinit");
	if(server_){
		server_->Close();
		delete server_;
		server_=nullptr;
	}
	exceptionthread_.Interrupt();
	exceptionthread_.Join();
}

void Exception::Send(unsigned short type,unsigned short id, const char *buf,int size) {
	node tmp = {0};
	if(size > 0) {
		tmp.buf = (char *)malloc(size);
		if(tmp.buf == NULL) {
			fprintf(stderr,"malloc failed!");
			return;
		}
		memset(tmp.buf,0,size);
		memcpy(tmp.buf,buf,size);
	}

	tmp.code = htonl(EVENT_CODE);
	tmp.type = htons(type);
	tmp.size = htonl(size);
	tmp.id = htons(id);

	MutexScopedLocker locker(mutex_);
	Message_Que.push(tmp);
	cond_.PostCond();                                   // 生产
	return;
}

bool Exception::IsConnected() {
	return connected_;
}

void Exception::SetSSD_Msg(int ssd_size, int ssd_vid)
{
	ssd_vid_ = ssd_vid;
	ssd_size_ = ssd_size;
	// log("ssd_vid_: 0x%lx ssd_size_: 0x%lx ",ssd_vid_,ssd_size_);
	return ;
}

void Exception::SendSSDMsg()
{
	// log("ssd_vid_: 0x%lx ssd_size_: 0x%lx ",ssd_vid_,ssd_size_);
	// SendEvent(event::EVENT_IFNO,event::SSD_MASSGE,"single ssd size is %dT !!! \r\n ssd vid is 0x%x !!! (0x1b4b is zhiyu)", ssd_size_, ssd_vid_);
	/*************************************************** 
	|	vid			changshang
	|	0x1b4b		zhi yu
	|
	*****************************************************/
	char ssd_manufacturer[256];
	switch(ssd_vid_)
	{
		case 0x1b4b:
			sprintf(ssd_manufacturer, "zhi yu");
			break;
		default:
			sprintf(ssd_manufacturer, "0x%x", ssd_vid_);
			break;
	}
	SendEvent(event::EVENT_IFNO,event::SSD_MASSGE,"VID(%s-%dt); %s",ssd_manufacturer,ssd_size_,ArmSoftwareVersion);
	
	return;
}

void Exception::SendException(Thread *thread) {
	int ret =0; node tmp; int size =0;
	while( !exceptionthread_.IsInterrupted() ) {
		
		LOG_DEBUG("","EVENT PORT thread 1!! %x",this);
		while( exc_client_ == nullptr ) {
			TcpSocket * client = server_->Accept(10);
			if(client) {
				log("-----------------accept event client......");
				exc_client_ = client;
				exc_client_->SetRecvTimeout(3000);
				exc_client_->SetSendTimeout(3000);
				/*client_->set_keepalive(3, 3, 3);*/
				SendSSDMsg();

				connected_ = true;
			} else {
				log("2.event server no accept client connect request!!!!!!");
			}
		}

		if( !exc_client_->IsAlive() ) {
			log("-----------------2.client leaving...");
			exc_client_->Close();exc_client_ = nullptr;
		}

		cond_.WaitCond(1);                           // 消费一个 定时1秒 1秒内消费完毕

		if(exc_client_ && exc_client_->IsConnected() && connected_) {
			LOG_DEBUG("","connected_ %d",Message_Que.empty());
			while(!Message_Que.empty()) {
				tmp = Message_Que.front();
				LOG_DEBUG("","Event send MESSAGE_HEADER");
				ret = exc_client_->Send((char*)&tmp,MESSAGE_HEADER);
				if(ret < 0) {
					fprintf(stderr,"send exception message header failed!\n");
					connected_ = false;
					exc_client_->Close();
					break;
				}

				size = ntohl(tmp.size);

				if(size > 0) {
					ret = exc_client_->Send(tmp.buf,size);
					if(ret == size) {
						free(tmp.buf);
						tmp.buf = NULL;
						LOG_DEBUG("Exception","free %d",size);
					} else {
						fprintf(stderr,"Event send %d,but %d actually",size,ret);
						connected_ = false;
						exc_client_->Close();
						break;
					}
				}

				{
					MutexScopedLocker locker(mutex_);  // 加大括号是为了尽快解锁
					Message_Que.pop();
				}
			}
	    }

	}
}

IMPLEMENT_SINGLETON(Exception);
} //namespace network