#include "net_main.h"
#include <functional>
#include "u_file.h"
#include "n_event.h"
#include "h_fpga.h"
#include "x_info.h"
#include <iostream>
#include <fstream>
#include "mode_man.h"
#include <sys/statvfs.h>
#include <climits>
#include <cstdint>
#define CMD_PORT 9009
#define EVENT_PORT 9011
extern "C"{
#include "filesystem.h"
#include "my_tree.h"
}
namespace network {
using namespace hardware;
using namespace xml;

static inline uint64_t ntohll_u64(uint64_t value) {
    uint32_t hi = static_cast<uint32_t>((value >> 32) & 0xFFFFFFFFULL);
    uint32_t lo = static_cast<uint32_t>(value & 0xFFFFFFFFULL);
    uint64_t host_hi = static_cast<uint64_t>(ntohl(hi));
    uint64_t host_lo = static_cast<uint64_t>(ntohl(lo));
    return (host_lo << 32) | host_hi;
}

FILE* NetServer::g_ai_store_fp = nullptr;
bool NetServer::g_is_storing = false;
pthread_mutex_t NetServer::g_store_mutex = PTHREAD_MUTEX_INITIALIZER;

NetServer::AnswerMapEntry NetServer::map_entry_[] = {
        /* 1.系统操作 */
        { (short)0x0102, &NetServer::UpdataTime },
        { (short)0x0103, &NetServer::SystemReboot },
        { (short)0x0104, &NetServer::Get_Device_Work_State },

		/* 2.NVME相关命令 */
        { (short)0x0200, &NetServer::Write_Nvme_Control  },
        { (short)0x0201, &NetServer::Read_Nvme_Control },
        { (short)0x0202, &NetServer::Preview_Channel_Select },
        { (short)0x0203, &NetServer::Preview_Contol },
        { (short)0x0204, &NetServer::Preview_File },
        { (short)0x0205, &NetServer::FiberReplayControl },

        /* 3.文件操作相关命令 */
        { (short)0x0300, &NetServer::CreateFileOrDir },
        { (short)0x0301, &NetServer::DeleteFileOrDir },
        { (short)0x0302, &NetServer::RenameFileOrDir },
        { (short)0x0303, &NetServer::UploadFileList  },
        { (short)0x0304, &NetServer::Format_NVME  },
        { (short)0x0305, &NetServer::Set_File_Name_Ruler  },

        /* 4.寄存器相关命令 */
        { (short)0x0400, &NetServer::WriteFpgaRegister },
    	{ (short)0x0401, &NetServer::ReadFpgaRegister  },

        /*5 .EMMC相关操作 */
        { (short)0x0500, &NetServer::EMMCCreateFileOrDir },
        { (short)0x0501, &NetServer::EMMCDeleteFileOrDir },
        { (short)0x0502, &NetServer::EMMCRenameFileOrDir },
        { (short)0x0503, &NetServer::EMMCUploadFileList  },

        /*AI板过来的数据*/
        { (short)0x0600, &NetServer::AIProcessData  },
        { (short)0x0601, &NetServer::StartAIfile  },
        { (short)0x0602, &NetServer::StopAIfile  },

	        /*遥测数据*/
	         { (short)0x0700, &NetServer::TelemetryFeedback  },
	         { (short)0x0701, &NetServer::TelemetryTemperatureFeedback  },
	         { (short)0x0702, &NetServer::VersionFeedback  },
			    { (short)0, NULL },


};

NetServer::NetServer() {  
    server_=nullptr;
    client_=nullptr;
    down_channel_ = -1;
    current_port_ = 0;  // 初始化端口标识
}
void handle_pipe(int sig) {
    //不做任何处理即可
}
int NetServer::Init(int port) {  // 修正：补充参数类型
    current_port_ = port;  // 记录当前监听的端口
    struct sigaction action;
    action.sa_handler = &handle_pipe;
    sigemptyset(&action.sa_mask);
    action.sa_flags = 0;
    sigaction(SIGPIPE, &action, NULL);
     /* init server */
    if(server_) return 0;
    server_ = new TcpSocket;
    int ret = server_->CreateServer(port);  // 使用传入的端口创建服务端
    if ( ret ) {
        log("1.create server on port %d fail %d", port, ret);
        return -1;
    }
    log("1.create server on port %d ok......", port);
    Exception::GetInstance()->Init(EVENT_PORT,nullptr);

    return thread_.Run(&NetServer::ServiceLoop,this,Thread::PRIORITY_HIGH);
}
void NetServer::DeInit() { 
    if(server_){server_->Close();delete server_;server_=nullptr;}
    Exception::GetInstance()->Deinit();
}
void NetServer::ServiceLoop(Thread * thread){
    sleep(3);
    char * common_buffer = (char*)malloc(0x800000);
    log("1.ServerLoop start on port %d", current_port_);  // 日志输出端口
    while( thread_.IsInterrupted() == false ) {
        if(client_==nullptr) {
            if(!server_->IsConnected()){
                int ret = server_->CreateServer(current_port_);  // 使用当前端口
                if ( ret ) {
                    log("1.create server on port %d fail %d", current_port_, ret);
                    std::this_thread::sleep_for (std::chrono::seconds(1));
    		        continue;
                }
                log("1.create server on port %d ok......", current_port_);
            }
            client_ = server_->Accept(10);
            if(client_!=nullptr) {
                client_->SetRecvTimeout(3000);
                client_->SetSendTimeout(3000);
                struct sockaddr_in peerAddr;
                socklen_t  peerLen = sizeof(peerAddr);
                int peerfd = client_->GetSocketId();
                getpeername(peerfd, (struct sockaddr *)&peerAddr, &peerLen);
                char pc_ip[INET_ADDRSTRLEN] = {0};
                inet_ntop(AF_INET, &peerAddr.sin_addr, pc_ip, sizeof(pc_ip));
                log("1.client pc address = %s, connected to port %d", pc_ip, current_port_);

                server_->Close();
            } else {
    	        log("1.server on port %d no accept client.!!!!!!", current_port_);
            }
        }
        if(client_!=nullptr) {
            log("start recv on port %d...", current_port_);
            char recv_buf[256] = {0} ;
            int ret = client_->RecvFully(&recv_buf,16);
            if(ret>0) {
                Request * req_head = (Request *)&recv_buf;
                req_head->cmd_code = ntohl(req_head->cmd_code);

                req_head->length = ntohl(req_head->length);
                uint32_t business_data_len = req_head->length; // 解析后的业务数据长度
                uint32_t total_data_len = 16 + business_data_len; // 总数据长度（头部16B + 业务数据
                
                //printf("req_head->cmd_code:0x%08x,req_head->length:0x%08x,req_head->index:0x%08x\n\r",req_head->cmd_code,req_head->length,req_head->index);

                if(req_head->cmd_code == CMD_CODE) {
                    if(req_head->length>0){
                        char * msg = common_buffer;
                        if( (req_head->length+16) > 0x800000 ) {
                            LOG_ERROR("","common_buffer is not enough!!!");
                        }
                        ret = client_->RecvFully((void *)(msg+16),req_head->length);
                        if(ret>0) { 
                            memcpy(msg, &recv_buf, sizeof(Request));
                            log("[TCP RECV] 最终传递给ProcMessage的消息总长度: %d 字节", total_data_len);

                            ProcMessage(msg);    
                            
                        } else {
                            log("1.client leaving...when recv msg on port %d.!!!!!!", current_port_);
                            if(client_){client_->Close();delete client_; client_=nullptr;network::Exception::GetInstance()->SendSSDMsg();}
                        }
                    } else {
                        
                         ProcMessage((char*)&recv_buf);
                    }
                } else {
                    log("1.cmd_code 0x%08x error on port %d.!!!!!!", req_head->cmd_code, current_port_);
                }
            } else {
                log("1.client leaving...when recv head on port %d.!!!!!!", current_port_);
                if(client_){client_->Close();delete client_; client_=nullptr;network::Exception::GetInstance()->SendSSDMsg();}
            }
        }
    }
    free(common_buffer);
}

void NetServer::ProcMessage(char * msg) {  
    Request *request = (Request *)msg;
    request->index = ntohs(request->index);
    if((request->index != 0x401) && (request->index != 0x400))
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
int NetServer::SendResponse(Response *response) {  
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
int NetServer::SendResponse(ClassResponse *response) {  
    Response *res = response->GetResponse();
    SendResponse(res);
    return 0;
}
void NetServer::ReportUnknowRequest(Request* request) {  
    log("1.ReportUnknowRequest %d", request->index);
    ClassRequest Request_t(request);
    ClassResponse response(sizeof(int));
    int ret = -1;
    ret = htonl(ret);
    response.WritePayload(&ret, 0, sizeof(int));
    response.WriteCount(Request_t.GetCount());
    ret = SendResponse(&response);
}

/* 系统指令 */
int NetServer::UpdataTime(Request *request)			/* 0x102 ok*/ {  
    int ret = 0 ;
	ClassRequest Request_t(request);
	int size = Request_t.GetPayloadSize();
    if( size != request->length ) {
        log("1.Data length not same,opcode = 0x%x !!!!!!",request->index);
    }

    time_t tNow = 0;

    // 保持 8 字节！对方发的就是 8 字节！
    if (size != 8) {
        log("invalid timestamp payload size:%d, expect 8", size);
        ret = -1;
    } else {
        uint64_t net_time = 0;
        if (Request_t.GetPayload(&net_time, 0, 8) != 0) {
            log("get 8-byte timestamp payload failed");
            ret = -1;
        } else {
            // 只取低 32 位正确时间戳 1764923108
            uint32_t real_time = (uint32_t)net_time;
            tNow = (time_t)real_time;

            // 打印正确时间戳
            log("recv real timestamp: %u", real_time);
        }
    }

    if (ret == 0) {
        struct tm tmNow;
        localtime_r(&tNow, &tmNow);  // 线程安全

        // ===================== 打印要设置的时间 =====================
        LOG_WARN("","=====================================");
        LOG_WARN("","即将设置系统时间：");
        LOG_WARN("","%04d-%02d-%02d %02d:%02d:%02d",
            tmNow.tm_year + 1900,
            tmNow.tm_mon + 1,
            tmNow.tm_mday,
            tmNow.tm_hour,    // 去掉错误 +8
            tmNow.tm_min,
            tmNow.tm_sec);
        LOG_WARN("","timestamp = %u", (uint32_t)tNow);
        LOG_WARN("","=====================================");

        struct timeval set_tv;
        set_tv.tv_sec = tNow;
        set_tv.tv_usec = 0;
        if (settimeofday(&set_tv, (struct timezone *)0) != 0) {
            log("settimeofday failed");
            ret = -1;
        } else {
            log("set system time success!!!");
        }
    }

    /* res */
    ClassResponse response(sizeof(int));
	response.WriteType(request->index);
	ret = htonl(ret);
	response.WritePayload(&ret, 0, sizeof(int));
	response.WriteCount(Request_t.GetCount());
	SendResponse(&response);

    return 0;
}

int NetServer::SystemReboot(Request *request)			/* 0x102 ok*/ {  
    int ret = 0 ;
	ClassRequest Request_t(request);
	int size = Request_t.GetPayloadSize();
    if( size != request->length ) {
        log("1.Data length not same,opcode = 0x%x !!!!!!",request->index);
    }

    /* res */
    ClassResponse response(sizeof(int));
	response.WriteType(request->index);
	ret = htonl(ret);
	response.WritePayload(&ret, 0, sizeof(int));
	response.WriteCount(Request_t.GetCount());
	ret = SendResponse(&response);
    /* 要求先回包后再进行重启操作 */
    sync();
    sleep(1);
    system("reboot");

    return 0;
}

int NetServer::Get_Device_Work_State(Request *request)			/* 0x104 ok*/ {  
    unsigned int ret = 0 ;
	ClassRequest Request_t(request);
	int size = Request_t.GetPayloadSize();
    if( size != request->length ) {
        log("1.Data length not same,opcode = 0x%x !!!!!!",request->index);
    }

    ret = ModeManager::GetInstance()->Get_work_state();
    log("work_state:0x%x",ret);

    /* res */
    ClassResponse response(sizeof(int));
	response.WriteType(request->index);
	ret = htonl(ret);
	response.WritePayload(&ret, 0, sizeof(int));
	response.WriteCount(Request_t.GetCount());
	ret = SendResponse(&response);

    return 0;
}

/* 1.寄存器相关命令 DONE */
int NetServer::WriteFpgaRegister(Request *request)  	/* 0x400*/ {  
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
        unsigned long aligment_addr = (phy_addr/4096)*4096;
        unsigned long reg_offset = phy_addr - aligment_addr;
        printf("[0x400][reg-%d] write begin phy=0x%lx align=0x%lx offset=0x%lx value=0x%x\n",
            i, phy_addr, aligment_addr, reg_offset, value);
        fflush(stdout);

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
        printf("[0x400][reg-%d] open /dev/mem ok, fd=%d\n", i, fd);
        fflush(stdout);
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
        printf("[0x400][reg-%d] mmap ok, vir=%p\n", i, vir_addr);
        fflush(stdout);
        printf("[0x400][reg-%d] writing... phy=0x%lx value=0x%x\n", i, phy_addr, value);
        fflush(stdout);
        *(vir_addr + reg_offset/4) = value;
        int readback = *(vir_addr + reg_offset/4);
        printf("[0x400][reg-%d] write done phy=0x%lx value=0x%x readback=0x%x\n", i, phy_addr, value, readback);
        fflush(stdout);
        close(fd);
        munmap((void*)vir_addr,8192);
        printf("[0x400][reg-%d] close+munmap done\n", i);
        fflush(stdout);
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
int NetServer::ReadFpgaRegister(Request *request)		/* 0x401*/ {  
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
        Request_t.GetPayload(&high, (i*8)+0, 4);
        Request_t.GetPayload(&low, (i*8)+4, 4);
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
/* 2.配置命令 */  /* TODO 读盘操作 写盘操作 */
int NetServer::FiberReplayControl(Request *request)		/* 0x203 ok*/ {  
    int ret = 0 ;
	ClassRequest Request_t(request);
	int size = Request_t.GetPayloadSize();
    if( size != request->length ) {
        log("1.Data length not same,opcode = 0x%x !!!!!!",request->index);
    }
    /* payload(legacy): [mask:4][size_mb:4][file_path]
       payload(new):    [mask:4][size_mb:4][start_mb:4][file_path] */
    char file_name[512] = {0};
    int channel = 0,mask = -1;
    unsigned int replay_size = 0;
    unsigned int offset_mb = 0;
    int file_name_offset = 8;
    int payload_ret = 0;

    if(size < 4){
        log("[fiber] payload too short, size:%d", size);
        ret = -1;
    }
    if(ret == 0){
        payload_ret = Request_t.GetPayload(&mask, 0, 4);
        if(payload_ret != 0){
            log("[fiber] get replay mask failed, size:%d", size);
            ret = -1;
        }else{
            mask = ntohl(mask);
        }
    }
    if((ret == 0) && (mask != 0)){
        if(size < 8){
            log("[fiber] payload too short for replay start, size:%d", size);
            ret = -1;
        }else{
            payload_ret = Request_t.GetPayload(&replay_size, 4, 4);
            if(payload_ret != 0){
                log("[fiber] get replay_size failed, size:%d", size);
                ret = -1;
            }else{
                replay_size = ntohl(replay_size);
            }
        }
    }
    if((ret == 0) && (mask != 0) && (size >= 12)){
        unsigned int offset_candidate = 0;
        payload_ret = Request_t.GetPayload(&offset_candidate, 8, 4);
        if(payload_ret == 0){
            offset_candidate = ntohl(offset_candidate);
            int has_filename_after_offset = (size > 12);
            if(has_filename_after_offset &&
               (offset_candidate <= (BD_COUNT_8T * 4)) &&
               ((offset_candidate % 4) == 0)){
                offset_mb = offset_candidate;
                file_name_offset = 12;
            }else if(has_filename_after_offset && (offset_candidate != 0)){
                log("[fiber] ignore replay start_mb:%u, keep legacy payload parse", offset_candidate);
            }
        }else{
            log("[fiber] get replay offset failed, size:%d", size);
            ret = -1;
        }
    }
    if((ret == 0) && (mask != 0)){
        if(size <= file_name_offset){
            log("[fiber] filename missing, size:%d file_name_offset:%d", size, file_name_offset);
            ret = -1;
        }else if((size - file_name_offset) >= (int)sizeof(file_name)){
            log("[fiber] filename too long, size:%d file_name_offset:%d", size, file_name_offset);
            ret = -1;
        }else{
            payload_ret = Request_t.GetPayload(&file_name, file_name_offset, size-file_name_offset);
            if(payload_ret != 0){
                log("[fiber] get replay filename failed, size:%d file_name_offset:%d", size, file_name_offset);
                ret = -1;
            }
        }
    }

    log("[fiber] channel:%d mask:%d replay_size_mb:%u offset_mb:%u file:%s",
        channel,mask,replay_size,offset_mb,file_name);

    if(mask){
        if(Is_Write_){
            log("[fiber] start replay: stop record first");
            ModeManager::GetInstance()->StopRecord(channel,file_name);
            Is_Write_ = 0;
        }
        if(Is_Read_){
            log("[fiber] start replay: stop previous replay first");
            ModeManager::GetInstance()->StopReplay(channel);
            Is_Read_ = 0;
        }
        if(ret == 0){
            if(replay_size > (unsigned int)INT_MAX){
                log("[fiber] replay_size overflow, replay_size:%u", replay_size);
                ret = -1;
            }else if(ModeManager::GetInstance()->Set_Replay_size((int)replay_size) != 0){
                ret = -1;
            }else{
                ret = ModeManager::GetInstance()->StartFiberReplay(channel,file_name,offset_mb,replay_size);
            }
            if(ret == 0){
                Is_Read_ = 1;
            }
        }
    }else{
        ModeManager::GetInstance()->StopReplay(channel);
        Is_Read_ = 0;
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

int NetServer::Write_Nvme_Control(Request *request)		/* 0x200 ok*/ {  
    int ret = -1;
	ClassRequest Request_t(request);
	int size = Request_t.GetPayloadSize();
    if( size != request->length ) {
        log("1.Data length not same,opcode = 0x%x !!!!!!",request->index);
    }
    /* logic */

    char file_name[512] = {0};int channel = -1,mask = -1;
    if((size < 8) || (size > 511)){
        log("invalid record control payload size:%d",size);
    }else if((Request_t.GetPayload(&channel, 0, 4) == 0) &&
             (Request_t.GetPayload(&mask, 4, 4) == 0) &&
             (Request_t.GetPayload(&file_name, 8, size-8) == 0)){
        channel = ntohl(channel);
        mask = ntohl(mask);
        log("channel=0x%x mask=%d filename:%s",channel,mask,file_name);
        if( mask ) {
            if( Is_Write_ ){
                log("This is Start Record=====Record Not Stop=========pre stop.!!!\r\n");
                ModeManager::GetInstance()->StopRecord(channel,file_name);
                Is_Write_ = 0;
            }
            if( Is_Read_ ) {
                log("This is Start Record=====Replay Not Stop=========pre stop.!!!\r\n");
                ModeManager::GetInstance()->StopReplay(channel);
                Is_Read_ = 0;
            }
            ret = ModeManager::GetInstance()->StartRecord(channel,file_name);
            Is_Write_ = (ret == 0) ? 1 : 0;
            /* 测试 */
            /* ModeManager::GetInstance()->Start_Preview();
            ModeManager::GetInstance()->Set_Preview_channel(1); */
        } else {
            ret = ModeManager::GetInstance()->StopRecord(channel,file_name);
            Is_Write_ = 0;
        }
    }

    /* response */
	ClassResponse response(sizeof(int));
	response.WriteType(request->index);
	int response_value = htonl(ret);
	response.WritePayload(&response_value, 0, sizeof(int));
	response.WriteCount(Request_t.GetCount());
	return SendResponse(&response);
}

int NetServer::Read_Nvme_Control(Request *request)		/* 0x201 ok*/ {  
    int ret = 0 ;
	ClassRequest Request_t(request);
	int size = Request_t.GetPayloadSize();
    if( size != request->length ) {
        log("1.Data length not same,opcode = 0x%x !!!!!!",request->index);
    }
    /* logic */

    /* payload(legacy): [mask:4][size_mb:4][file_path]
       payload(new):    [mask:4][size_mb:4][start_mb:4][file_path] */
    char file_name[512] = {0};
    int channel = -1,mask = -1;
    unsigned int replay_size = 0;
    unsigned int offset_mb = 0;
    int file_name_offset = 8;
    int payload_ret = 0;
    if(size < 4){
        log("payload too short for replay control, size:%d", size);
        ret = -1;
    }
    /* Request_t.GetPayload(&channel, 0, 4);
    channel = ntohl(channel); */
    if(ret == 0){
        payload_ret = Request_t.GetPayload(&mask, 0, 4);
        if(payload_ret != 0){
            log("get replay mask failed, size:%d", size);
            ret = -1;
        }
        mask = ntohl(mask);
    }
    if((ret == 0) && (mask != 0)){
        if(size < 8){
            log("payload too short for replay start, size:%d", size);
            ret = -1;
        }else{
            payload_ret = Request_t.GetPayload(&replay_size, 4, 4);
            if(payload_ret != 0){
                log("get replay_size failed, size:%d", size);
                ret = -1;
            }else{
                replay_size = ntohl(replay_size);
            }
        }
    }
    if((ret == 0) && (mask != 0) && (size >= 12)){
        unsigned int offset_candidate = 0;
        payload_ret = Request_t.GetPayload(&offset_candidate, 8, 4);
        if(payload_ret == 0){
            offset_candidate = ntohl(offset_candidate);
            int has_filename_after_offset = (size > 12);
            if(has_filename_after_offset &&
               (offset_candidate <= (BD_COUNT_8T * 4)) &&
               ((offset_candidate % 4) == 0)){
                offset_mb = offset_candidate;
                file_name_offset = 12;
            }else if(has_filename_after_offset && (offset_candidate != 0)){
                log("ignore replay start_mb:%u, keep legacy payload parse", offset_candidate);
            }
        }else{
            log("get replay offset field failed, size:%d", size);
            ret = -1;
        }
    }
    if((ret == 0) && (mask != 0)){
        if(size <= file_name_offset){
            log("filename missing in replay start payload, size:%d file_name_offset:%d", size, file_name_offset);
            ret = -1;
        }else if((size - file_name_offset) >= (int)sizeof(file_name)){
            log("filename is too long, size:%d file_name_offset:%d", size, file_name_offset);
            ret = -1;
        } else {
            payload_ret = Request_t.GetPayload(&file_name, file_name_offset, size-file_name_offset);
            if(payload_ret != 0){
                log("get replay filename failed, size:%d file_name_offset:%d", size, file_name_offset);
                ret = -1;
            }
        }
    }
    log("mask=%d replay_size:%d offset_mb:%u filename:%s",mask,replay_size,offset_mb,file_name);
    if( mask ) {
        if( Is_Write_ ){
            log("This is Start Replay=====Record Not Stop=========pre stop.!!!");
            ModeManager::GetInstance()->StopRecord(channel,file_name);
            Is_Write_ = 0;
        }
        if( Is_Read_ ) {
            log("This is Start Replay=====Replay Not Stop=========pre stop.!!!");
            ModeManager::GetInstance()->StopReplay(channel);
            Is_Read_ = 0;
        }
        if(ret == 0){
            if(replay_size > (unsigned int)INT_MAX){
                log("replay_size overflow, replay_size:%u", replay_size);
                ret = -1;
            }else if(ModeManager::GetInstance()->Set_Replay_size((int)replay_size) != 0){
                ret = -1;
            }else{
                ret = ModeManager::GetInstance()->StartReplay(channel,file_name,offset_mb);
            }
            if(ret == 0){
                Is_Read_ = 1;
            }
        }
    } else {
        ModeManager::GetInstance()->StopReplay(channel);
        Is_Read_ = 0;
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

int NetServer::Preview_Channel_Select(Request *request)		/* 0x202 ok*/ {  
    int ret = 0 ;
	ClassRequest Request_t(request);
	int size = Request_t.GetPayloadSize();
    if( size != request->length ) {
        log("1.Data length not same,opcode = 0x%x !!!!!!",request->index);
    }
    /* logic */
    int chnl_num = -1;
    Request_t.GetPayload(&chnl_num, 0, 4);
    chnl_num = ntohl(chnl_num);

    log("chnl_num=%d",chnl_num);
    if((chnl_num < 1) || (chnl_num > 8)){
        log("illgel channel_num !!!!");
        ret = -1;
    }else{
        ModeManager::GetInstance()->Set_Preview_channel(chnl_num);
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

int NetServer::Preview_Contol(Request *request)		/* 0x203 ok*/ {  
    int ret = 0 ;
	ClassRequest Request_t(request);
	int size = Request_t.GetPayloadSize();
    if( size != request->length ) {
        log("1.Data length not same,opcode = 0x%x !!!!!!",request->index);
    }
    /* logic */
    int mask = -1;
    Request_t.GetPayload(&mask, 0, 4);
    mask = ntohl(mask);

    log("mask = %d",mask);
    if(mask == 1){
        ModeManager::GetInstance()->Start_Preview();
    }else if(mask == 0){
        ModeManager::GetInstance()->Stop_Preview();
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

int NetServer::Preview_File(Request *request)		/* 0x204 ok*/ {  
    int ret = 0 ;
	ClassRequest Request_t(request);
	int size = Request_t.GetPayloadSize();
    if( size != request->length ) {
        log("1.Data length not same,opcode = 0x%x !!!!!!",request->index);
    }
    /* logic */
    char file_name[512] = {0};
    int mask = -1;
    Request_t.GetPayload(&mask, 0, 4);
    mask = ntohl(mask);
    Request_t.GetPayload(&file_name, 4, size-4);
    log("mask=%d filename:%s",mask,file_name);
    if(mask == 1){
        ModeManager::GetInstance()->Start_Preview_File(file_name);
    }else{
        ModeManager::GetInstance()->Stop_Preview_File();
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

/* 3.文件操作相关命令 */  /* TODO 具体路径？  文件列表？*/
int NetServer::CreateFileOrDir(Request *request)		/* 0x300 ok*/ {
    int ret = 0 ;
	ClassRequest Request_t(request);
	int size = Request_t.GetPayloadSize();
    if( size != request->length ) {
        log("1.Data length not same,opcode = 0x%x !!!!!!",request->index);
    }
    /* logic */
    unsigned int type = 0;
    char cur_path[1024] = {0};
    Request_t.GetPayload(&type, 0, 4);
    /* cur_path的二级指针？ */
    if((size-4) >= 1024){
        log("path is too long !");
        ret = -1;
    }
    Request_t.GetPayload(&cur_path, 4, size-4);
    type = ntohl(type);
    log("type:0x%x cur_path:%s",type,cur_path);
    ret = ModeManager::GetInstance()->CreateFile(type,cur_path);

    /* response */
	ClassResponse response(sizeof(int));
	response.WriteType(request->index);
	ret = htonl(ret);
	response.WritePayload(&ret, 0, sizeof(int));
	response.WriteCount(Request_t.GetCount());
	ret = SendResponse(&response);
	return ret;
}

int NetServer::DeleteFileOrDir(Request *request)		/* 0x301 ok*/ {
    int ret = 0 ;
	ClassRequest Request_t(request);
	int size = Request_t.GetPayloadSize();
    if( size != request->length ) {
        log("1.Data length not same,opcode = 0x%x !!!!!!",request->index);
    }
    /* logic */
    unsigned int type = 0;
    char cur_path[512] = {0};
    Request_t.GetPayload(&type, 0, 4);
    /* cur_path的二级指针？ */
    if((size-4) >= 512){
        log("path is too long !");
        ret = -1;
    }
    Request_t.GetPayload(&cur_path, 4, size-4);
    type = ntohl(type);
    log("type:0x%x cur_path:%s",type,cur_path);
    ret = ModeManager::GetInstance()->DeleteFile(type,cur_path);

    /* response */
	ClassResponse response(sizeof(int));
	response.WriteType(request->index);
	ret = htonl(ret);
	response.WritePayload(&ret, 0, sizeof(int));
	response.WriteCount(Request_t.GetCount());
	ret = SendResponse(&response);
	return ret;
}

int NetServer::RenameFileOrDir(Request *request)		/* 0x302 ok*/ {
    int ret = 0 ;
	ClassRequest Request_t(request);
	int size = Request_t.GetPayloadSize();
    if( size != request->length ) {
        log("1.Data length not same,opcode = 0x%x !!!!!!",request->index);
    }
    /* logic */
    char * old_path = NULL;
    char * new_path = NULL;
    unsigned int type = 0;
    char cur_path[512] = {0};
    Request_t.GetPayload(&type, 0, 4);
    /* cur_path的二级指针？ */
    if((size-4) >= 512){
        log("path is too long !");
        ret = -1;
    }
    Request_t.GetPayload(&cur_path, 4, size-4);
    type = ntohl(type);
    log("cur_path:%s",cur_path);
    old_path = strtok(cur_path,"|");
    new_path = strtok(NULL,"|");
    log("type:0x%x old_path:%s new_path:%s",type,old_path,new_path);
    ret = ModeManager::GetInstance()->RenameFile(type,old_path,new_path);

    /* response */
	ClassResponse response(sizeof(int));
	response.WriteType(request->index);
	ret = htonl(ret);
	response.WritePayload(&ret, 0, sizeof(int));
	response.WriteCount(Request_t.GetCount());
	ret = SendResponse(&response);
	return ret;
}

int NetServer::UploadFileList(Request *request)		    /* 0x303 ok*/ {
    int ret = 0 ;
	ClassRequest Request_t(request);
	int size = Request_t.GetPayloadSize();
    if( size != request->length ) {
        log("1.Data length not same,opcode = 0x%x !!!!!!",request->index);
    }
    /* logic */
    int Mask = 0;
    int length = 0;
    char *buffer = NULL;
    Request_t.GetPayload(&Mask, 0, 4);
    Mask = ntohl(Mask);
    if(Mask == 0xEB9055AA){
        /* save_all_file_on_list(); */
        /* write_dirent_struct_file(FILESYSTEM_ROOT); */
        ModeManager::GetInstance()->GetFileList();
        ifstream ifile;
        ifile.open(DIRENT_STRUCT_FILE_PATH, ios_base::in);
        if(ifile.is_open()){
            ifile.seekg (0,std::ios::end);
            length = ifile.tellg();
            buffer = (char*)malloc(length+1);
            buffer[length] = 0;
            ifile.seekg(0, ifile.beg);
            ifile.read(buffer,length);
            
        }
        else{
            log("no %s",DIRENT_STRUCT_FILE_PATH);
        }
    } else {
        log("Mask num is error : %x",Mask);
    }
    /* response */
	ClassResponse response(length);
	response.WriteType(request->index);
	response.WritePayload((void*)buffer,0,length);
	response.WriteCount(Request_t.GetCount());
	ret = SendResponse(&response);
    //printf("%s :\n\r%s\n",DIRENT_STRUCT_FILE_PATH, buffer);
    free(buffer);
	return ret;
}

int NetServer::Format_NVME(Request *request){
    int ret = -1;
	ClassRequest Request_t(request);
	int size = Request_t.GetPayloadSize();
    if( size != request->length ) {
        log("1.Data length not same,opcode = 0x%x !!!!!!",request->index);
    }
    /* logic */
    if(size < 4){
        log("format payload too short, size:%d",size);
    } else {
        unsigned int Mask = 0;
        if(Request_t.GetPayload(&Mask, 0, 4) != 0){
            log("get format mask failed");
        } else if(ntohl(Mask) == 0xFFFFFFFF){
            ret = ModeManager::GetInstance()->Format_NVME();
        } else {
            log("Mask num is error : %x",ntohl(Mask));
        }
    }
    /* response */
	ClassResponse response(sizeof(int));
	response.WriteType(request->index);
	int response_value = htonl(ret);
	response.WritePayload(&response_value, 0, sizeof(int));
	response.WriteCount(Request_t.GetCount());
	return SendResponse(&response);
}


int NetServer::Set_File_Name_Ruler(Request *request){
    int ret = 0 ;
	ClassRequest Request_t(request);
	int size = Request_t.GetPayloadSize();
    if( size != request->length ) {
        log("1.Data length not same,opcode = 0x%x !!!!!!",request->index);
    }
    /* logic */
    char * old_path = NULL;
    char * new_path = NULL;
    char cur_path[512] = {0};
    if((size) >= 512){
        log("path is too long !");
        ret = -1;
    }
    if(size >= 3){
        Request_t.GetPayload(&cur_path, 0, size);
        log("cur_path:%s",cur_path);
        ModeManager::GetInstance()->Set_file_name_prefix_suffix(cur_path);
    }else {
        log("no file name set");
        ModeManager::GetInstance()->Set_file_name_prefix_suffix(NULL);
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
int NetServer::EMMCCreateFileOrDir(Request *request)		/* 0x300 ok*/ {
    int ret = 0 ;
	ClassRequest Request_t(request);
	int size = Request_t.GetPayloadSize();
    if( size != request->length ) {
        log("1.Data length not same,opcode = 0x%x !!!!!!",request->index);
    }
    /* logic */
    unsigned int type = 0;
    char cur_path[1024] = {0};
    Request_t.GetPayload(&type, 0, 4);
    /* cur_path的二级指针？ */
    if((size-4) >= 1024){
        log("path is too long !");
        ret = -1;
    }
    Request_t.GetPayload(&cur_path, 4, size-4);
    type = ntohl(type);
    log("type:0x%x cur_path:%s",type,cur_path);
    ret = ModeManager::GetInstance()->CreateFile(type,cur_path);

    /* response */
	ClassResponse response(sizeof(int));
	response.WriteType(request->index);
	ret = htonl(ret);
	response.WritePayload(&ret, 0, sizeof(int));
	response.WriteCount(Request_t.GetCount());
	ret = SendResponse(&response);
	return ret;
}

int NetServer::EMMCDeleteFileOrDir(Request *request)		/* 0x301 ok*/ {
    int ret = 0 ;
	ClassRequest Request_t(request);
	int size = Request_t.GetPayloadSize();
    if( size != request->length ) {
        log("1.Data length not same,opcode = 0x%x !!!!!!",request->index);
    }
    /* logic */
    unsigned int type = 0;
    char cur_path[512] = {0};
    Request_t.GetPayload(&type, 0, 4);
    /* cur_path的二级指针？ */
    if((size-4) >= 512){
        log("path is too long !");
        ret = -1;
    }
    Request_t.GetPayload(&cur_path, 4, size-4);
    type = ntohl(type);
    log("type:0x%x cur_path:%s",type,cur_path);
    ret = ModeManager::GetInstance()->DeleteFile(type,cur_path);

    /* response */
	ClassResponse response(sizeof(int));
	response.WriteType(request->index);
	ret = htonl(ret);
	response.WritePayload(&ret, 0, sizeof(int));
	response.WriteCount(Request_t.GetCount());
	ret = SendResponse(&response);
	return ret;
}

int NetServer::EMMCRenameFileOrDir(Request *request)		/* 0x302 ok*/ {
    int ret = 0 ;
	ClassRequest Request_t(request);
	int size = Request_t.GetPayloadSize();
    if( size != request->length ) {
        log("1.Data length not same,opcode = 0x%x !!!!!!",request->index);
    }
    /* logic */
    char * old_path = NULL;
    char * new_path = NULL;
    unsigned int type = 0;
    char cur_path[512] = {0};
    Request_t.GetPayload(&type, 0, 4);
    /* cur_path的二级指针？ */
    if((size-4) >= 512){
        log("path is too long !");
        ret = -1;
    }
    Request_t.GetPayload(&cur_path, 4, size-4);
    type = ntohl(type);
    log("cur_path:%s",cur_path);
    old_path = strtok(cur_path,"|");
    new_path = strtok(NULL,"|");
    log("type:0x%x old_path:%s new_path:%s",type,old_path,new_path);
    ret = ModeManager::GetInstance()->RenameFile(type,old_path,new_path);

    /* response */
	ClassResponse response(sizeof(int));
	response.WriteType(request->index);
	ret = htonl(ret);
	response.WritePayload(&ret, 0, sizeof(int));
	response.WriteCount(Request_t.GetCount());
	ret = SendResponse(&response);
	return ret;
}

int NetServer::EMMCUploadFileList(Request *request)		    /* 0x303 ok*/ {
    int ret = 0 ;
	ClassRequest Request_t(request);
	int size = Request_t.GetPayloadSize();
    if( size != request->length ) {
        log("1.Data length not same,opcode = 0x%x !!!!!!",request->index);
    }
    /* logic */
    int Mask = 0;
    int length = 0;
    char *buffer = NULL;
    Request_t.GetPayload(&Mask, 0, 4);
    Mask = ntohl(Mask);
    if(Mask == 0xEB9055AA){
        /* save_all_file_on_list(); */
        /* write_dirent_struct_file(FILESYSTEM_ROOT); */
        ModeManager::GetInstance()->GetFileList();
        ifstream ifile;
        ifile.open(DIRENT_STRUCT_FILE_PATH, ios_base::in);
        if(ifile.is_open()){
            ifile.seekg (0,std::ios::end);
            length = ifile.tellg();
            buffer = (char*)malloc(length+1);
            buffer[length] = 0;
            ifile.seekg(0, ifile.beg);
            ifile.read(buffer,length);
            
        }
        else{
            log("no %s",DIRENT_STRUCT_FILE_PATH);
        }
    } else {
        log("Mask num is error : %x",Mask);
    }
    /* response */
	ClassResponse response(length);
	response.WriteType(request->index);
	response.WritePayload((void*)buffer,0,length);
	response.WriteCount(Request_t.GetCount());
	ret = SendResponse(&response);
    //printf("%s :\n\r%s\n",DIRENT_STRUCT_FILE_PATH, buffer);
    free(buffer);
	return ret;
}
static int create_storage_dir() {
    struct stat dir_stat;
    if (stat(STORAGE_ROOT, &dir_stat) == 0) {
        if (S_ISDIR(dir_stat.st_mode)) {
            return 0;  // 目录已存在
        } else {
            printf("Error: %s is not a directory!\n", STORAGE_ROOT);
            return -1;
        }
    }

    // 递归创建目录（0755：所有者读写执行，其他读执行）
    if (mkdir(STORAGE_ROOT, 0755) != 0) {
        printf("Error: Create directory %s failed!\n", STORAGE_ROOT);
        return -1;
    }
    printf("Info: Create directory %s success!\n", STORAGE_ROOT);
    return 0;
}

/*开启文件存储*/
int NetServer::StartAIfile(Request *request)
{
    if (request == nullptr) {
        log("[ERROR] StartAIfile: request is NULL");
        return -1;
    }

    ClassRequest Request_t(request);
    int ret = -1;  // 函数返回int，0=成功，-1=失败（修复原返回NULL错误）

    // 1. 校验payload长度（至少1字节存Mask）
    int payload_size = Request_t.GetPayloadSize();
    if (payload_size != request->length) {
        log("[WARNING] StartAIfile: Data length not same, opcode=0x%x", request->index);
    }
    if (payload_size < 1) {
        log("[ERROR] StartAIfile: payload too short (size=%d < 1)", payload_size);
        return ret;
    }

    // 2. 读取Mask参数（处理GetPayload返回值）
    uint8_t Mask = 0;
    if (Request_t.GetPayload(&Mask, 0, 1) != 0) {
        log("[ERROR] StartAIfile: read Mask failed");
        return ret;
    }

    // 3. 校验启动参数
    if (Mask != START_STORE_PARAM) {
        log("[ERROR] StartAIfile: invalid Mask (0x%02X != 0x%02X)", Mask, START_STORE_PARAM);
        printf("AI EMMC CREATE FILE FAILE!!!\n");
        return ret;
    }

    // 4. 加锁（多线程安全）
    pthread_mutex_lock(&g_store_mutex);


    if (g_ai_store_fp != nullptr) {
        fclose(g_ai_store_fp);
        g_ai_store_fp = nullptr;
        log("[WARNING] StartAIfile: closed existing store file");
    }

    // 6. 创建存储目录
    if (create_storage_dir() != 0) {
        log("[ERROR] StartAIfile: create storage dir failed");
        pthread_mutex_unlock(&g_store_mutex);
        return ret;
    }

    // 7. 按时间创建文件（精确到秒，避免重名）
    time_t now = time(NULL);
    struct tm* tm_ptr = localtime(&now);
    if (tm_ptr == NULL) {
        log("[ERROR] StartAIfile: Get local time failed");
        pthread_mutex_unlock(&g_store_mutex);
        return ret;
    }

    char file_path[256] = {0};
    strftime(file_path, sizeof(file_path),
             STORAGE_ROOT "%Y%m%d_%H%M%S_AI.raw", tm_ptr);

    // 8. 打开文件（二进制写模式，不存在则创建）
    g_ai_store_fp = fopen(file_path, "wb");
    if (g_ai_store_fp == nullptr) {
        log("[ERROR] StartAIfile: open file %s failed (errno=%d)", file_path, errno);
        pthread_mutex_unlock(&g_store_mutex);
        return ret;
    }

    // 9. 设置文件权限
    chmod(file_path, FILE_PERMISSION);

    // 10. 更新存储状态
    g_is_storing = true;
    ret = 0;  // 启动成功
    log("[INFO] StartAIfile: create storage file success -> %s", file_path);

    // 11. 解锁
    pthread_mutex_unlock(&g_store_mutex);
    /* response */
	ClassResponse response(sizeof(int));
	response.WriteType(request->index);
	ret = htonl(ret);
	response.WritePayload(&ret, 0, sizeof(int));
	response.WriteCount(Request_t.GetCount());
	ret = SendResponse(&response);

    return ret;
}
int NetServer::StopAIfile(Request *request) {
    if (request == nullptr) {
        log("[ERROR] StopAIfile: request is NULL");
        return -1;
    }

    ClassRequest Request_t(request);
    int ret = -1;

    // 1. 读取Mask参数（校验是否为停止指令）
    int payload_size = Request_t.GetPayloadSize();
    if (payload_size < 1) {
        log("[ERROR] StopAIfile: payload too short");
        return ret;
    }

    uint8_t Mask = 0;
    if (Request_t.GetPayload(&Mask, 0, 1) != 0) {
        log("[ERROR] StopAIfile: read Mask failed");
        return ret;
    }

    if (Mask != STOP_STORE_PARAM) {
        log("[ERROR] StopAIfile: invalid Mask (0x%02X != 0x%02X)", Mask, STOP_STORE_PARAM);
        return ret;
    }
    // 2. 加锁
    pthread_mutex_lock(&g_store_mutex);

    // 3. 关闭文件（无论是否正在存储）
    if (g_ai_store_fp != nullptr) {
        fclose(g_ai_store_fp);
        g_ai_store_fp = nullptr;
        g_is_storing = false;
        log("[INFO] StopAIfile: storage file closed successfully");
        ret = 0;
    } else {
        log("[WARNING] StopAIfile: no storage file is open");
        ret = 0;  // 无文件可关也算处理成功
    }

    // 4. 解锁
    pthread_mutex_unlock(&g_store_mutex);
        /* response */
	ClassResponse response(sizeof(int));
	response.WriteType(request->index);
	ret = htonl(ret);
	response.WritePayload(&ret, 0, sizeof(int));
	response.WriteCount(Request_t.GetCount());
	ret = SendResponse(&response);

    return ret;
}

/*AI板的数据*/
int NetServer::AIProcessData(Request *request) {
    if (request == nullptr) {
        log("[ERROR] AIProcessData: request is NULL");
        return -1;
    }

    ClassRequest Request_t(request);
    int ret = 0;
    const int FIXED_HEADER_LEN = 2; // 固定头部长度：帧计数(2B)
    #define MAX_AI_DATA_LEN 8*1024*1024 // 单包最大1MB（可根据实际图像大小调整）

    // 1. 加锁（避免与Start/Stop函数并发访问文件句柄）
    pthread_mutex_lock(&g_store_mutex);

    // 2. 检查是否正在存储（文件已创建）
    if (!g_is_storing || g_ai_store_fp == nullptr) {
        log("[DEBUG] AIProcessData: not in storing state, skip data (cmd=0x%x)", request->index);
        pthread_mutex_unlock(&g_store_mutex);
        return 0; // 不处理数据，返回成功（避免主控报错）
    }

    // 3. 读取Payload总长度
    int payload_total_len = Request_t.GetPayloadSize();
    if (payload_total_len <= 0) {
        log("[WARNING] AIProcessData: empty payload (cmd=0x%x)", request->index);
        pthread_mutex_unlock(&g_store_mutex);
        return -1;
    }

    // 4. 计算图像数据长度（Payload总长度 - 固定头部6字节）
    int image_data_len = payload_total_len - FIXED_HEADER_LEN;
    if (image_data_len <= 0) {
        log("[ERROR] AIProcessData: invalid payload (total_len=%d < 6, need fixed header)", 
            payload_total_len);
        pthread_mutex_unlock(&g_store_mutex);
        return -1;
    }

    // 5. 限制单包最大长度（避免超大包导致磁盘/内存压力）
    if (image_data_len > MAX_AI_DATA_LEN) {
        log("[ERROR] AIProcessData: image data too large (len=%d > %d)", 
            image_data_len, MAX_AI_DATA_LEN);
        pthread_mutex_unlock(&g_store_mutex);
        return -1;
    }

    // 6. 获取Payload起始地址（需跳过前6字节固定头部）
    void* payload_start = Request_t.GetPayloadAddr();
    if (payload_start == nullptr) {
        log("[ERROR] AIProcessData: get payload addr failed (cmd=0x%x, total_len=%d)",
            request->index, payload_total_len);
        pthread_mutex_unlock(&g_store_mutex);
        return -1;
    }
    // 图像数据起始地址 = Payload起始地址 + 6字节（跳过固定头部）
    uint8_t* image_data_start = static_cast<uint8_t*>(payload_start) + FIXED_HEADER_LEN;

    // 7. （可选）解析固定头部信息（帧计数、宽、高），用于调试日志
    uint16_t frame_count = 0;
    uint16_t width = 0;
    uint16_t height = 0;
    // 注意：需确认客户端发送的是大端序还是小端序，此处假设为网络字节序（大端），需转换为主机字节序
    frame_count = *(reinterpret_cast<uint16_t*>(payload_start)); // 帧计数（2B）
    width = ntohs(*(reinterpret_cast<uint16_t*>(reinterpret_cast<uint8_t*>(payload_start) + 2)));   // 宽（2B）
    height = ntohs(*(reinterpret_cast<uint16_t*>(reinterpret_cast<uint8_t*>(payload_start) + 4)));  // 高（2B
    log("[DEBUG] AIProcessData: frame=%d, width=%d, height=%d, image_len=%d",
        frame_count, width, height, image_data_len);

    // 8. 二次校验存储状态（防御性编程）
    if (!g_is_storing || g_ai_store_fp == nullptr) {
        log("[WARNING] AIProcessData: storing stopped during lock, skip write");
        pthread_mutex_unlock(&g_store_mutex);
        return 0;
    }

    // 9. 写入文件（仅写入图像数据域）
    size_t written_len = fwrite(
        image_data_start,  // 图像数据起始地址（跳过6字节）
        1,                  // 每个元素1字节（二进制原始数据）
        image_data_len,     // 要写入的长度（图像数据长度）
        g_ai_store_fp       // 文件句柄
    );

    if (written_len != image_data_len) {
        // 补充errno，方便定位磁盘/权限问题
        log("[ERROR] AIProcessData: write failed (frame=%d, written=%zu, expect=%d, errno=%d, msg=%s)",
            frame_count, written_len, image_data_len, errno, strerror(errno));
        // 写入失败时停止存储，避免后续数据丢失
        fclose(g_ai_store_fp);
        g_ai_store_fp = nullptr;
        g_is_storing = false;
        ret = -1;
    } else {
        // 实时刷新缓冲区（确保数据立即落盘，避免异常退出丢失）
        fflush(g_ai_store_fp);
        log("[DEBUG] AIProcessData: write success (frame=%d, stored=%zu B)",
            frame_count, written_len);
    }
    // 10. 解锁
    pthread_mutex_unlock(&g_store_mutex);

    return ret;
}

// 获取目录对应文件系统总容量
long long GetDirectoryCapacity(const char* dir_path) {
    struct statvfs fs_info;
    if (statvfs(dir_path, &fs_info) != 0) {
        log("[ERROR] GetDirectoryCapacity: statvfs failed for path %s, errno=%d", dir_path, errno);
        return -1;
    }

    long long total_size = (long long)fs_info.f_frsize * (long long)fs_info.f_blocks;
    return total_size;
}

// 修正函数名：GetDirectoryfreeCapacity -> GetDirectoryFreeCapacity
long long GetDirectoryFreeCapacity(const char* dir) {
    struct statvfs vfs_buf;
    if (statvfs(dir, &vfs_buf) != 0) {
        // 修正日志函数名标识，避免混淆
        log("[ERROR] GetDirectoryFreeCapacity: statvfs failed, errno=%d", errno);
        return -1;
    }
    uint64_t free_bytes = static_cast<uint64_t>(vfs_buf.f_bavail) * static_cast<uint64_t>(vfs_buf.f_frsize);
    return static_cast<long long>(free_bytes);
}

// 64位主机字节序转网络字节序（大端序）
static inline uint64_t htonll(uint64_t value) {
    return htobe64(value);
}

static uint64_t GetTotalSsdBytesByConfig() {
    const uint64_t single_disk_tb = static_cast<uint64_t>(mode::ModeManager::GetInstance()->GetSSDSize());
    const uint64_t disk_count = 4;
    const uint64_t bytes_per_tb = 1000ULL * 1000ULL * 1000ULL * 1000ULL;
    return single_disk_tb * disk_count * bytes_per_tb;
}

static uint64_t GetTotalSsdBdCount() {
    const int single_disk_tb = mode::ModeManager::GetInstance()->GetSSDSize();
    if (single_disk_tb == 1) return BD_COUNT_1T;
    if (single_disk_tb == 2) return BD_COUNT_2T;
    if (single_disk_tb == 4) return BD_COUNT_4T;
    if (single_disk_tb == 8) return BD_COUNT_8T;
    return 0;
}

static uint64_t GetSsdFreeCapacityBytes() {
    const uint64_t free_bd_count = static_cast<uint64_t>(filesystem_get_free_bd_count());
    const uint64_t total_bd_count = GetTotalSsdBdCount();
    const uint64_t total_ssd_bytes = GetTotalSsdBytesByConfig();

    if (total_bd_count == 0) {
        log("[ERROR] GetSsdFreeCapacityBytes: invalid total_bd_count, ssd_size=%d",
            mode::ModeManager::GetInstance()->GetSSDSize());
        return 0;
    }

    // Use 128-bit intermediate arithmetic to avoid overflow when multiplying
    // large capacities (for example 32TB) by block counts.
    const unsigned __int128 numerator =
        static_cast<unsigned __int128>(total_ssd_bytes) *
        static_cast<unsigned __int128>(free_bd_count);
    const uint64_t ssd_free_capacity = static_cast<uint64_t>(numerator / total_bd_count);
    log("GetSsdFreeCapacityBytes: free_bd_count=%llu, total_bd_count=%llu, total_ssd_bytes=%llu, ssd_free_capacity=%llu bytes",
        (unsigned long long)free_bd_count,
        (unsigned long long)total_bd_count,
        (unsigned long long)total_ssd_bytes,
        (unsigned long long)ssd_free_capacity);
    return ssd_free_capacity;
}

static uint32_t ParseArmVersionValue()
{
    const char *version = ArmSoftwareVersion;
    const char *tail = strrchr(version, '_');
    if((tail == nullptr) || (*(tail + 1) == '\0')){
        return 0xFFFFFFFFU;
    }

    uint32_t value = 0;
    for(const char *p = tail + 1; *p != '\0'; ++p){
        char ch = *p;
        uint32_t digit = 0;
        if((ch >= '0') && (ch <= '9')){
            digit = ch - '0';
        }else if((ch >= 'a') && (ch <= 'f')){
            digit = ch - 'a' + 10;
        }else if((ch >= 'A') && (ch <= 'F')){
            digit = ch - 'A' + 10;
        }else{
            return 0xFFFFFFFFU;
        }

        if(value > 0x0FFFFFFFU){
            return 0xFFFFFFFFU;
        }
        value = (value << 4) | digit;
    }

    return value;
}

int NetServer::TelemetryFeedback(Request *request) {
    if (request == nullptr) {
        log("[ERROR] TelemetryFeedback: request is NULL");
        return -1;
    }

    ClassRequest Request_t(request);

    const char* target_dir = "/run/media/mmcblk0p2/";

    long long mmc_total_capacity = 0;
    mmc_total_capacity = GetDirectoryCapacity(target_dir);
    if (mmc_total_capacity < 0) {
        log("[ERROR] TelemetryFeedback: failed to get MMC total capacity for path %s", target_dir);
        mmc_total_capacity = 0;
    }
    log("TelemetryFeedback: MMC 总容量 = %lld 字节", mmc_total_capacity);

    // MMC 剩余容量
    long long mmc_free_capacity = 0;
    mmc_free_capacity = GetDirectoryFreeCapacity(target_dir); 
    if (mmc_free_capacity < 0) {
        log("[ERROR] TelemetryFeedback: failed to get MMC free capacity for path %s", target_dir);
        mmc_free_capacity = 0;
    }
    log("TelemetryFeedback: MMC 剩余容量 = %lld 字节", mmc_free_capacity);

    // 明确协议数据大小
   // const size_t size_ret_code = sizeof(int);
    const size_t size_mmc_total = sizeof(uint64_t);
    const size_t size_mmc_free = sizeof(uint64_t);
    const size_t size_ssd = sizeof(int);
    const size_t size_ssd_free = sizeof(uint64_t);
    const size_t size_pl_temp = sizeof(int32_t);
    const size_t size_ps_temp = sizeof(int32_t);
    const size_t size_arm_version = sizeof(uint32_t);
    const size_t size_fpga_version = sizeof(uint32_t);

    int ssd_capacity_raw = mode::ModeManager::GetInstance()->GetSSDSize();
    const uint64_t ssd_free_capacity = GetSsdFreeCapacityBytes();
    const int32_t pl_temp_raw = static_cast<int32_t>(mode::ReadPlTemperature() * 100.0f);
    const int32_t ps_temp_raw = static_cast<int32_t>(mode::ReadPsTemperature() * 100.0f);
    const uint32_t arm_version = ParseArmVersionValue();
    int fpga_ret = FpgaMan::GetInstance()->GetVersion();
    const uint32_t fpga_version = (fpga_ret < 0) ? 0xFFFFFFFFU : static_cast<uint32_t>(fpga_ret);
    log("TelemetryFeedback: SSD 容量 = %d T", ssd_capacity_raw*4);
    log("TelemetryFeedback: SSD 剩余容量 = %llu 字节", (unsigned long long)ssd_free_capacity);
    log("TelemetryFeedback: PL 温度 = %d (0.01°C)", pl_temp_raw);
    log("TelemetryFeedback: PS 温度 = %d (0.01°C)", ps_temp_raw);
    log("TelemetryFeedback: ARM 版本 = 0x%08x", arm_version);
    log("TelemetryFeedback: FPGA 版本 = 0x%08x", fpga_version);

    const size_t total_response_size =
        size_mmc_total + size_mmc_free + size_ssd + size_ssd_free + size_pl_temp + size_ps_temp +
        size_arm_version + size_fpga_version;

    ClassResponse response(total_response_size);
    response.WriteType(request->index);

    size_t current_offset = 0;

    // 第二步：写入MMC总容量
    uint64_t mmc_total_net = htonll(static_cast<uint64_t>(mmc_total_capacity));
    response.WritePayload(&mmc_total_net, current_offset, size_mmc_total);
    current_offset += size_mmc_total;

    // 第三步：写入MMC剩余容量
    uint64_t mmc_free_net = htonll(static_cast<uint64_t>(mmc_free_capacity));
    response.WritePayload(&mmc_free_net, current_offset, size_mmc_free);
    current_offset += size_mmc_free;

    // 第四步：新增：写入SSD容量
    int ssd_net = htonl(ssd_capacity_raw*4); 
    response.WritePayload(&ssd_net, current_offset, size_ssd);
    current_offset += size_ssd;

    // 第五步：写入SSD剩余容量
    uint64_t ssd_free_capacity_net = htonll(ssd_free_capacity);
    response.WritePayload(&ssd_free_capacity_net, current_offset, size_ssd_free);
    current_offset += size_ssd_free;

    // 第六步：写入PL温度，单位0.01°C
    int32_t pl_temp_net = htonl(pl_temp_raw);
    response.WritePayload(&pl_temp_net, current_offset, size_pl_temp);
    current_offset += size_pl_temp;

    // 第七步：写入PS温度，单位0.01°C
    int32_t ps_temp_net = htonl(ps_temp_raw);
    response.WritePayload(&ps_temp_net, current_offset, size_ps_temp);
    current_offset += size_ps_temp;

    // 第八步：写入ARM版本号
    uint32_t arm_version_net = htonl(arm_version);
    response.WritePayload(&arm_version_net, current_offset, size_arm_version);
    current_offset += size_arm_version;

    // 第九步：写入FPGA版本号
    uint32_t fpga_version_net = htonl(fpga_version);
    response.WritePayload(&fpga_version_net, current_offset, size_fpga_version);
    current_offset += size_fpga_version;

    // 写入请求计数
    response.WriteCount(Request_t.GetCount());

    // 发送响应并获取发送结果
    int send_result = SendResponse(&response);

    // 打印发送结果并返回
    log("TelemetryFeedback: send response result = %d", send_result);
    return send_result;
}

int NetServer::TelemetryTemperatureFeedback(Request *request) {
    if (request == nullptr) {
        log("[ERROR] TelemetryTemperatureFeedback: request is NULL");
        return -1;
    }

    ClassRequest Request_t(request);

    const size_t size_pl_temp = sizeof(int32_t);
    const size_t size_ps_temp = sizeof(int32_t);
    const size_t total_response_size = size_pl_temp + size_ps_temp;

    const int32_t pl_temp_raw = static_cast<int32_t>(mode::ReadPlTemperature() * 100.0f);
    const int32_t ps_temp_raw = static_cast<int32_t>(mode::ReadPsTemperature() * 100.0f);
    log("TelemetryTemperatureFeedback: PL 温度 = %d (0.01°C)", pl_temp_raw);
    log("TelemetryTemperatureFeedback: PS 温度 = %d (0.01°C)", ps_temp_raw);

    ClassResponse response(total_response_size);
    response.WriteType(request->index);

    size_t current_offset = 0;
    int32_t pl_temp_net = htonl(pl_temp_raw);
    response.WritePayload(&pl_temp_net, current_offset, size_pl_temp);
    current_offset += size_pl_temp;

    int32_t ps_temp_net = htonl(ps_temp_raw);
    response.WritePayload(&ps_temp_net, current_offset, size_ps_temp);
    current_offset += size_ps_temp;

    response.WriteCount(Request_t.GetCount());
    int send_result = SendResponse(&response);
    log("TelemetryTemperatureFeedback: send response result = %d", send_result);
    return send_result;
}

int NetServer::VersionFeedback(Request *request)
{
    if(request == nullptr){
        log("[ERROR] VersionFeedback: request is NULL");
        return -1;
    }

    ClassRequest Request_t(request);
    uint32_t arm_version = ParseArmVersionValue();
    int fpga_ret = FpgaMan::GetInstance()->GetVersion();
    uint32_t fpga_version = (fpga_ret < 0) ? 0xFFFFFFFFU : static_cast<uint32_t>(fpga_ret);

    log("VersionFeedback: arm_version=0x%08x fpga_version=0x%08x", arm_version, fpga_version);

    ClassResponse response(sizeof(uint32_t) * 2);
    response.WriteType(request->index);

    uint32_t arm_version_net = htonl(arm_version);
    uint32_t fpga_version_net = htonl(fpga_version);
    response.WritePayload(&arm_version_net, 0, sizeof(arm_version_net));
    response.WritePayload(&fpga_version_net, sizeof(arm_version_net), sizeof(fpga_version_net));
    response.WriteCount(Request_t.GetCount());

    int send_result = SendResponse(&response);
    log("VersionFeedback: send response result = %d", send_result);
    return send_result;
}
// int NetServer::TelemetryFeedback(Request *request)
// {
//     /*下发数据反馈*/
//     if (request == nullptr) {
//         log("[ERROR] TelemetryFeedback: request is NULL");
//         return -1;
//     }
//     //获取速率容量，文件列表

//     ClassResponse response(sizeof(int));
// 	response.WriteType(request->index);
// 	ret = htonl(ret);
// 	response.WritePayload(&ret, 0, sizeof(int));
// 	response.WriteCount(Request_t.GetCount());
// 	ret = SendResponse(&response);
    

// }

/* 调试命令 */      /* 暂时没有使用的指令 */
#if 0
int NetServer::UartWriteFpgaRegister(Request *request)  	/* 0x402*/ {  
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
int NetServer::UartReadFpgaRegister(Request *request)		/* 0x403*/ {  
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
        Request_t.GetPayload(&high, (i*8)+0, 4);
        Request_t.GetPayload(&low, (i*8)+4, 4);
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
}; /*namespace network*/
