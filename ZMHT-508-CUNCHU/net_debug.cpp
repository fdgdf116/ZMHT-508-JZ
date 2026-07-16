#include "net_debug.h"
#include <functional>
#include "u_file.h"
#include "n_event.h"
#include "h_fpga.h"
#include "x_info.h"
#include <iostream>
#include <fstream>
#include <ifaddrs.h>
/* #define DEBUG_PORT 9016 */
#define DEBUG_PORT 9026

namespace network {
using namespace hardware;
using namespace xml;

NetDebug::AnswerMapEntry NetDebug::map_entry_[] = {
		{ (short)0x0100, &NetDebug::WriteFpgaRegister },
    	{ (short)0x0101, &NetDebug::ReadFpgaRegister },
#if 0
		{ (short)0x0102, &NetDebug::UartWriteFpgaRegister },
    	{ (short)0x0103, &NetDebug::UartReadFpgaRegister },
#endif
	    { (short)0, NULL },
};

NetDebug::NetDebug() {  
    server_=nullptr;client_=nullptr;
#if 0
    down_filename_.clear();
    down_channel_ = -1;
#endif
}
void handle_pipe_2(int sig) {
    //不做任何处理即可
}
int NetDebug::Init() {  
    struct sigaction action;
    action.sa_handler = &handle_pipe_2;
    sigemptyset(&action.sa_mask);
    action.sa_flags = 0;
    sigaction(SIGPIPE, &action, NULL);
     /* init server */
    if(server_) return 0;
    server_ = new TcpSocket;
    int ret = server_->CreateServer(DEBUG_PORT);
    if ( ret ) {
        log("1.create cmd server socket fail %d", ret);
        return -1;
    }
    log("1.create server ok......");
    UDP_handle_thread_.Run(&NetDebug::UDP_send_board_info, this,Thread::PRIORITY_NORMAL);
    return thread_.Run(&NetDebug::ServiceLoop,this,Thread::PRIORITY_HIGH);
}
void NetDebug::DeInit() { 
    if(server_){server_->Close();delete server_;server_=nullptr;}
}
void NetDebug::ServiceLoop(Thread * thread){
    int cpu = 0;//控制面跑在cpu0上
    cpu_set_t mask;
    CPU_ZERO(&mask);
    CPU_SET(cpu, &mask);
    if(pthread_setaffinity_np(pthread_self(),sizeof(mask),&mask)<0){
        perror("1.pthread_setaffinity_np!!!!!!");return;
    }
    sleep(3);
    log("1.ServerLoop start");
    while( thread_.IsInterrupted() == false ) {
        if(client_==nullptr) {
            if(!server_->IsConnected()){
                int ret = server_->CreateServer(DEBUG_PORT);
                if ( ret ) {
                    log("1.create cmd server socket fail %d", ret);
                    std::this_thread::sleep_for (std::chrono::seconds(1));
    		        continue;
                }
                log("1.create server ok......");
            }
            client_ = server_->Accept(10);
            if(client_!=nullptr) {
                client_->SetRecvTimeout(3000);
                client_->SetSendTimeout(3000);
                /*client_->set_keepalive(3, 10, 4);*/
#if 0
                struct sockaddr_in peerAddr;
                socklen_t  peerLen = sizeof(peerAddr);
                int peerfd = client_->GetSocketId();
                getpeername(peerfd, (struct sockaddr *)&peerAddr, &peerLen);
                char pc_ip[INET_ADDRSTRLEN] = {0};
                inet_ntop(AF_INET, &peerAddr.sin_addr, pc_ip, sizeof(pc_ip));
                log("1.cmd client pc address = %s",pc_ip);

                /* add event channel */
                Exception::GetInstance()->Init(pc_ip,EVENT_PORT);
#endif
                server_->Close();
            } else {
    	        //log("1.cmd server no accept client.!!!!!!");
            }
        }
        if(client_!=nullptr) {
            log("start recv...");
            char recv_buf[256] = {0} ;
            char * common_buffer = (char*)malloc(4096);
            int ret = client_->RecvFully(&recv_buf,16);
            if(ret>0) {
                Request * req_head = (Request *)&recv_buf;
                req_head->cmd_code = ntohl(req_head->cmd_code);
                req_head->length = ntohl(req_head->length);
                if(req_head->cmd_code == CMD_CODE) {
                    if(req_head->length>0){
                        char * msg = common_buffer;
                        if( (req_head->length+16) > 4096 ) {
                            msg = (char *)malloc(16+req_head->length);
                        }
                        ret = client_->RecvFully((void *)(msg+16),req_head->length);
                        if(ret>0) { 
                            memcpy(msg, &recv_buf, sizeof(Request));
                            ProcMessage(msg);
                        } else {
                            log("1.client leaving...when recv msg.!!!!!!");
                            if(client_){client_->Close();delete client_; client_=nullptr;}
                            //Exception::GetInstance()->Disconnect();
                        }
                    } else {
                        ProcMessage((char*)&recv_buf);
                    }
                } else {
                    log("1.cmd_code %#x error.!!!!!!",req_head->cmd_code);
                }
            } else {
                log("1.client leaving...when recv head.!!!!!!");
                if(client_){client_->Close();delete client_; client_=nullptr;}
                //Exception::GetInstance()->Disconnect();
            }
            free(common_buffer);
        }
    }
}
void NetDebug::ProcMessage(char * msg) {  
    Request *request = (Request *)msg;
    request->index = ntohs(request->index);
    log("1.Start ProcMessage, length 0x%x count 0x%x cmd 0x%x",request->length,ntohs(request->count),request->index);
    const AnswerMapEntry *map_entry = map_entry_;
    while (map_entry->index != 0 ) {
        if (map_entry->index == request->index) {
            (this->*map_entry->func)(request);
            return;
        }
        map_entry++;
    }
    ReportUnknowRequest(request);
}
int NetDebug::SendResponse(Response *response) {  
    if (client_ != NULL) {
        int size = sizeof(Response) + ntohl(response->length);
        int ret = client_->Send((void*)response, size);
        if(ret <= 0) {
            log("1.socket disconnecting...when send response.!!!!!!");
            client_ = NULL;
        }
        return 0;
    } else {
        log("1.No client connected !!!!!!");
        return FAIL;
    }
}
int NetDebug::SendResponse(ClassResponse *response) {  
    Response *res = response->GetResponse();
    SendResponse(res);
    return 0;
}
void NetDebug::ReportUnknowRequest(Request* request) {  
    log("1.ReportUnknowRequest %d", request->index);
    ClassRequest Request_t(request);
    ClassResponse response(sizeof(int));
    int ret = -1;
    ret = htonl(ret);
    response.WritePayload(&ret, 0, sizeof(int));
    response.WriteCount(Request_t.GetCount());
    ret = SendResponse(&response);
}
/* 4.调试命令 */
int NetDebug::WriteFpgaRegister(Request *request)  	/* 0x400*/ {  
    int ret = 0 ;
	ClassRequest Request_t(request);
	int size = Request_t.GetPayloadSize();
    if( size != request->length ) {
        log("1.Data length not same,opcode = 0x%x !!!!!!",request->index);
    }
    /* logic */
    unsigned long phy_addr;unsigned int high,low,value;
    for(int i=0;i<size/12;i++){
        Request_t.GetPayload(&high,i*12,4);
        Request_t.GetPayload(&low,i*12+4,4);
        Request_t.GetPayload(&value,i*12+8,4);
        high = ntohl(high);
        low = ntohl(low);
        value = ntohl(value);
        phy_addr = high;
        phy_addr = phy_addr<<32;
        phy_addr |= low;
        int fd = open("/dev/mem",O_RDWR);
        if(fd<0){
            perror("open /dev/mem fail");ret=-1;
            SendEvent(event::EVENT_ERROR,event::RESERVED_MEM_ERROR,"open mem fail");
            ClassResponse response(sizeof(int));
            response.WriteType(request->index);
            response.WriteCount(Request_t.GetCount());
            ret = htonl(ret);
            response.WritePayload(&ret, 0, sizeof(int));
            ret = SendResponse(&response);
            return ret;
        }
        unsigned long aligment_addr = (phy_addr/4096)*4096;
        int* vir_addr = (int*)mmap(NULL,8192,PROT_READ|PROT_WRITE,MAP_SHARED,fd,aligment_addr);
        if( vir_addr == MAP_FAILED ) {
            perror("mmap fail.!!!!!!\n");
            SendEvent(event::EVENT_ERROR,event::RESERVED_MEM_ERROR,"open mmap fail.!!!!!!");
            ret=-1;
            ClassResponse response(sizeof(int));
            response.WriteType(request->index);
            response.WriteCount(Request_t.GetCount());
            ret = htonl(ret);
            response.WritePayload(&ret, 0, sizeof(int));
            ret = SendResponse(&response);
            close(fd);
            return ret;
        }
        /*log("addr:0x%lx     value:0x%x",phy_addr,value);*/    //DEBUG
        *(vir_addr + (phy_addr-aligment_addr)/4) = value;
        close(fd);
        munmap((void*)vir_addr,8192);
    }
    /* response */
	ClassResponse response(sizeof(int));
	response.WriteType(request->index);
	ret = htonl(ret);
	response.WritePayload(&ret, 0, sizeof(int));
	response.WriteCount(Request_t.GetCount());
	ret = SendResponse(&response);
	return ret;
}
int NetDebug::ReadFpgaRegister(Request *request)		/* 0x401*/ {  
    int ret = 0 ;
	ClassRequest Request_t(request);
	int size = Request_t.GetPayloadSize();
    if( size != request->length ) {
        log("1.Data length not same,opcode = 0x%x !!!!!!",request->index);
    }
    /* logic */
    int * value = (int *)malloc(size);int pos=0;
    memset(value,0,size);
    for(int i=0;i<size/8;i++){
        unsigned long phy_addr;unsigned int high,low;
        Request_t.GetPayload(&high, 0, 4);
        Request_t.GetPayload(&low, 4, 4);
        high = ntohl(high);
        low = ntohl(low);
        phy_addr = high;
        phy_addr = phy_addr<<32;
        phy_addr |= low;
        int fd = open("/dev/mem",O_RDWR);
        if(fd<0){
            perror("open /dev/mem fail");ret=-1;
            SendEvent(event::EVENT_ERROR,event::RESERVED_MEM_ERROR,"open mem fail");
            ClassResponse response(sizeof(int));
            response.WriteType(request->index);
            response.WriteCount(Request_t.GetCount());
            ret = htonl(ret);
            response.WritePayload(&ret, 0, sizeof(int));
            ret = SendResponse(&response);
            return ret;
        }
        unsigned long aligment_addr = (phy_addr/4096)*4096;
        int* vir_addr = (int*)mmap(NULL,8192,PROT_READ|PROT_WRITE,MAP_SHARED,fd,aligment_addr);
        if( vir_addr == MAP_FAILED ) {
            perror("mmap fail.!!!!!!\n");
            SendEvent(event::EVENT_ERROR,event::RESERVED_MEM_ERROR,"open mmap fail.!!!!!!");
            ret=-1;
            ClassResponse response(sizeof(int));
            response.WriteType(request->index);
            response.WriteCount(Request_t.GetCount());
            ret = htonl(ret);
            response.WritePayload(&ret, 0, sizeof(int));
            ret = SendResponse(&response);
            close(fd);
            return ret;
        }
        value[pos++] = *(vir_addr + (phy_addr-aligment_addr)/4);
        close(fd);
        munmap((void*)vir_addr,8192);
    }
    /* response */
	ClassResponse response(pos*4);
	response.WriteType(request->index);
	response.WritePayload(value, 0, pos*4);
	response.WriteCount(Request_t.GetCount());
	ret = SendResponse(&response);
	return ret;
}

#if 0
int NetDebug::UartWriteFpgaRegister(Request *request)  	/* 0x402*/ {  
    int ret = 0 ;
    int uartNum = 0;
    log("into cmd 0402 handle func");
	ClassRequest Request_t(request);
	int size = Request_t.GetPayloadSize();
    if( size != request->length ) {
        log("1.Data length not same,opcode = 0x%x !!!!!!",request->index);
    }
    Request_t.GetPayload(&uartNum,0,4);
    uartNum = ntohl(uartNum);
    /* logic */
    unsigned long phy_addr;unsigned int high,low,value;
    for(int i=0;i<size/12;i++){
        Request_t.GetPayload(&high,(i*12)+4,4);
        Request_t.GetPayload(&low,(i*12+4)+4,4);
        Request_t.GetPayload(&value,(i*12+8)+4,4);
        high = ntohl(high);
        low = ntohl(low);
        value = ntohl(value);
        phy_addr = high;
        phy_addr = phy_addr<<32;
        phy_addr |= low;
        /* log("addr:%lx     value:%x",phy_addr,value); */    //DEBUG
        ret = ModeManager::GetInstance()->UartWriteReg(uartNum,phy_addr,value);
        if(ret<0){
            perror("Uart Write Reg failed!!!");
            //SendEvent(event::EVENT_ERROR,event::RESERVED_MEM_ERROR,"open mem fail");
            ClassResponse response(sizeof(int));
            response.WriteType(request->index);
            response.WriteCount(Request_t.GetCount());
            ret = htonl(ret);
            response.WritePayload(&ret, 0, sizeof(int));
            ret = SendResponse(&response);
            return ret;
        }

    }

    /* response */
	ClassResponse response(sizeof(int));
	response.WriteType(request->index);
	ret = htonl(ret);
	response.WritePayload(&ret, 0, sizeof(int));
	response.WriteCount(Request_t.GetCount());
	ret = SendResponse(&response);
	return ret;
}
int NetDebug::UartReadFpgaRegister(Request *request)		/* 0x403*/ {  
    int ret = 0 ;
    int uartNum = 0;
    log("into cmd 0403 handle func");
	ClassRequest Request_t(request);
	int size = Request_t.GetPayloadSize();
    if( size != request->length ) {
        log("1.Data length not same,opcode = 0x%x !!!!!!",request->index);
    }
    Request_t.GetPayload(&uartNum,0,4);
    uartNum = ntohl(uartNum);
    /* logic */
    int * value = (int *)malloc(size);int pos=0;
    memset(value,0,size);
    for(int i=0;i<size/8;i++){
        unsigned long phy_addr;unsigned int high,low;
        Request_t.GetPayload(&high, 0, 4);
        Request_t.GetPayload(&low, 4, 4);
        high = ntohl(high);
        low = ntohl(low);
        phy_addr = high;
        phy_addr = phy_addr<<32;
        phy_addr |= low;

        value[i] = ModeManager::GetInstance()->UartReadReg(uartNum,phy_addr);

    }
    /* response */
	ClassResponse response(pos*4);
	response.WriteType(request->index);
	response.WritePayload(value, 0, pos*4);
	response.WriteCount(Request_t.GetCount());
	ret = SendResponse(&response);
	return ret;
}
#endif

string getLocalIP(){
    int inet_sock;
    struct ifreq ifr;
    char ip[32]={0};

    inet_sock = socket(AF_INET, SOCK_DGRAM, 0);
    strcpy(ifr.ifr_name, "eth1");
    ioctl(inet_sock, SIOCGIFADDR, &ifr);
    strcpy(ip, inet_ntoa(((struct sockaddr_in *)&ifr.ifr_addr)->sin_addr));
    close(inet_sock);
    return string(ip);
}

string get_match_local_ip(struct sockaddr_in * peer_atrtr){
    struct ifaddrs *addrs;
    struct ifaddrs *addr;
    void *tmp_addr;
    char ip_str[INET_ADDRSTRLEN];
    // 获取所有网络接口信息
    if (getifaddrs(&addrs) == -1) {
        perror("getifaddrs");
        exit(EXIT_FAILURE);
    }
    // 遍历链表查找有效 IP 地址
    for (addr = addrs; addr != NULL; addr = addr->ifa_next) {
        // 忽略非 IPv4 接口和无效地址
        if (addr->ifa_addr == NULL || addr->ifa_addr->sa_family != AF_INET)
            continue;
        tmp_addr = &((struct sockaddr_in*)addr->ifa_addr)->sin_addr;
        printf("tmp_addr :0x%x peer_atrtr addr:0x%x \n", *(int *)tmp_addr,(*(int *)(&peer_atrtr->sin_addr)));
        if(((*(int *)tmp_addr)&0xFFFFFF) == ((*(int *)(&peer_atrtr->sin_addr))&0xFFFFFF)){
            inet_ntop(AF_INET, tmp_addr, ip_str, INET_ADDRSTRLEN);
            printf("%s: %s\n", addr->ifa_name, ip_str);
        }
    }
    freeifaddrs(addrs);
    
    return string(ip_str);
}

void NetDebug::UDP_send_board_info(Thread *thread)
{
    int sock_fd = -1;
	if ((sock_fd = socket(AF_INET, SOCK_DGRAM, 0)) == -1)
	{
		LOG_ERROR(""," sock_fd error");
		return;
	}

	// 广播地址
	struct sockaddr_in from;
    struct sockaddr_in peer_attr;
	memset(&from, 0, sizeof(struct sockaddr_in));
    memset(&peer_attr, 0, sizeof(struct sockaddr_in));
	from.sin_family = AF_INET;
	from.sin_addr.s_addr = htonl(INADDR_ANY);
	from.sin_port = htons(6000);

	if(bind(sock_fd,(struct sockaddr *)&(from), sizeof(struct sockaddr_in)) == -1)
	{
		LOG_ERROR("","sock_fd bind error");
		return;
	}

	int len = sizeof(sockaddr_in);
	char recv_buf[48] = {0};

	while(UDP_handle_thread_.IsInterrupted() == false)
	{
		//从广播地址接受消息
		int ret=recvfrom(sock_fd, recv_buf, 48, 0, (struct sockaddr*)&peer_attr,(socklen_t*)&len);
		if(ret<=0)
		{
			LOG_ERROR("","sock_fd recv error");
		}
		else if(!strcmp(recv_buf+8,GET_IP))
		{
            string local_ip = get_match_local_ip(&peer_attr);
            //printf("recv from peer IP:%s loacl IP:%s \n",inet_ntoa(peer_attr.sin_addr),inet_ntoa(from.sin_addr));
			printf("recv msg:%s\n", recv_buf+8);
            //string local_ip = getLocalIP();
            char send_buf[128] = {0};
            *(unsigned int*) send_buf = htonl(0x08CCF0FF);
            *(((unsigned int*) send_buf)+1) = htonl(3+local_ip.length());
            sprintf(send_buf+8,"IP:%s",local_ip.data());
            sendto(sock_fd, send_buf, 3+8+local_ip.length(), 0, (struct sockaddr *)&peer_attr, sizeof(peer_attr));
		}
        memset(recv_buf, 0, sizeof(recv_buf));
		sleep(3);
	}

	return;

}


}