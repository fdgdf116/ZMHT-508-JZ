#include "m_replay.h"
#include "common.h"
#include "x_hardware.h"
#include "logger.h"
#include "h_fpga.h"
#include "u_file.h"
#include "n_event.h"
#include "log.h"
extern "C"{
#include "filesystem.h"
}

#define XRMMAP_DRV_MAGIC 'M'
#define XRMMAP_IOC_SET_PHYBASE_ADDR		_IOR(XRMMAP_DRV_MAGIC, 0x01,uint64_t)
#define XRMMAP_IOC_CACHE_INVALIDATE  	_IOR(XRMMAP_DRV_MAGIC, 0x02,unsigned int)

namespace mode {
using namespace network;

ReplayChannel::ReplayChannel(int index, int nvme_id,NvmeCmdQueue** ncq,Relink * data_socket,Relink * preview_socket){
    index_=index;
    send_ringbuf_=nullptr;
    send_dma_0 = nullptr;
    send_dma_1 = nullptr;
    nvme_id_=nvme_id;
    nvme_queue_ = ncq;
    last_consumer_count_=0;
    last_product_count_=0;
    cpu_index_ = CPU_NUMS - (index +1);
    nvme_id_=0;
    is_replay_ = 0;
    send_socket_ = data_socket;
    preview_socket_ = preview_socket;
}
ReplayChannel::~ReplayChannel(){
    UnMapAddrPhy2Vir(vir_ps1_,pl_ddr_size_);
    UnMapAddrPhy2Vir(vir_ps2_,pl_ddr_size_);
    if(send_ringbuf_){
        delete send_ringbuf_;
        send_ringbuf_=nullptr;
    }
    if(send_dma_0){
        delete send_dma_0;
        send_dma_0 = nullptr;
    }
    if(send_dma_1){
        delete send_dma_1;
        send_dma_1 = nullptr;
    }
}
int ReplayChannel::Init(){
    int ret=0, begin_GB=0, size_GB=1800;
    log("into replay init !");
    string path = "/system/hardware/replay_channel/index_" + to_string(index_);
    ret |= HardwareXml::GetInstance()->GetAttributeByInt(path.data(), "beginGB", &begin_GB);
	ret |= HardwareXml::GetInstance()->GetAttributeByInt(path.data(), "sizeGB", &size_GB);
	if(ret) { /* 2个通道 begin~size : 分别为 0~1800 0~1800 */
        //SendEvent(event::EVENT_ERROR,event::XML_NO_FOUND,"get xml info error.!!!!!!");
		log("get nvme size error.!!!!!!!");
	}
    nvme_begin_sector_ = begin_GB*1000; /* 0 */
	nvme_total_sector_ = size_GB*1000;  /* 1800000/2 */
    ret = 0;
    HardwareXml * x_hw = HardwareXml::GetInstance();
    ret |= x_hw->GetAttributeByInt64(path.data(),"r_ddr1",&ps_look_ddr1_);
    ret |= x_hw->GetAttributeByInt64(path.data(),"r_ddr2",&ps_look_ddr2_);
    /* 回放是回放到dma，所以不需要操作ps的ddr，测试时验证数据正确性和可靠性可能需要用一下ps的ddr */
    ret |= x_hw->GetAttributeByInt64(path.data(), "plddr", &pl_phyaddr_);
    ret |= x_hw->GetAttributeByInt64(path.data(),"plddr_size",&pl_ddr_size_);
    ret |= x_hw->GetAttributeByInt(path.data(),"unit_size",&unit_size_);
    /* 获取hardware.xml中设置的prp_list */
    ret |= HardwareXml::GetInstance()->GetAttributeByInt("/system/hardware/nvme_prp_size", "prp_size", &nvme_prp_size_);
    log("ps_look_ddr1_:0x%x ps_look_ddr2_:0x%x pl_phyaddr_:0x%x pl_ddr_size_:0x%x unit_size_:0x%x prp_size:0x%x",ps_look_ddr1_,ps_look_ddr2_,pl_phyaddr_,pl_ddr_size_,unit_size_,nvme_prp_size_);
	if(ret) { /* ps look pl_ddr addr */
        //SendEvent(event::EVENT_ERROR,event::XML_NO_FOUND,"get xml info error.!!!!!!");
		log("get ps look ddr error.!!!!!!!");
	}
    send_ringbuf_ = new FpgaBuf((int*)pl_phyaddr_,(long long)pl_ddr_size_,unit_size_);
    // log("%#lx,%#lx,%#x",pl_phyaddr_,ps_phyaddr_,unit_size_);
    send_ringbuf_->Reset();

    send_dma_0 = new Sgdma(index_,Sgdma::MM2S);
    send_dma_1 = nullptr;
    if(send_dma_0 == nullptr){
        log("create txdma object failed");
        return -1;
    }
    if(send_dma_0->Init() != 0){
        log("init txdma failed");
        return -1;
    }
    send_dma_0->SetDmaMode(index_,pl_phyaddr_);
#if 0
    vir_ps1_ = MapAddrPhy2Vir(ps_look_ddr1_,pl_ddr_size_);
    vir_ps2_ = MapAddrPhy2Vir(ps_look_ddr2_,pl_ddr_size_);
     printf("--mem--ps_phyaddr1_:0x%llx ps_phyaddr2_:0x%llx  -ddr_size_:0x%llx ---\n", ps_look_ddr1_, ps_look_ddr2_, pl_ddr_size_);
#else
    int fd = open("/dev/xrmmap_drv",O_RDWR);
    if(fd<0){
        printf("open /dev/xrmmap_drv fail \n");
        return -1;
    }
    printf("--xrmmap_drv--ps_phyaddr_:0x%llx -ddr_size_:0x%llx ---\n", ps_look_ddr1_, pl_ddr_size_);
    ret = ioctl(fd,XRMMAP_IOC_SET_PHYBASE_ADDR,ps_look_ddr1_);
    if(ret < 0)
    {
        close(fd);
        printf("-ioctl XRMMAP_IOC_SET_PHYBASE_ADDR error--\n");
        return -1;
    }

    vir_ps1_ = (int *)mmap(NULL,pl_ddr_size_,PROT_READ|PROT_WRITE,MAP_SHARED,fd,0);
    if(vir_ps1_ == MAP_FAILED){
        perror("-----mmap-------\n");
        close(fd);
        return -1;
    }

    printf("--xrmmap_drv--ps_phyaddr_:0x%llx -ddr_size_:0x%llx ---\n", ps_look_ddr2_, pl_ddr_size_);
    ret = ioctl(fd,XRMMAP_IOC_SET_PHYBASE_ADDR,ps_look_ddr2_);
    if(ret < 0)
    {
        close(fd);
        printf("-ioctl XRMMAP_IOC_SET_PHYBASE_ADDR error--\n");
        return -1;
    }
    vir_ps2_ = (int *)mmap(NULL,pl_ddr_size_,PROT_READ|PROT_WRITE,MAP_SHARED,fd,0);
    if(vir_ps2_ == MAP_FAILED){
        perror("-----mmap-------\n");
        close(fd);
        return -1;
    }
    close(fd);
#endif


	return OK;
}
int ReplayChannel::Start(int file_fd) {
    //int begin = beginMB;            /* 开始地址 */
	//int size  = endMB - beginMB;    /* 回放个数 */
    if(send_th_.joinable() || fiber_send_th_.joinable())
		return FAIL;

    is_replay_ = 0;
    is_preview_ = 0;
    log("into replay_thread    !!!!!!!!!!!!!!");
    send_th_ = std::move(std::thread(&ReplayChannel::ThreadProc,this,file_fd));
    log("run replay_thread  succese  !!!!!!!!!!!!!!");
	return OK;
}
int ReplayChannel::Fiber_Start(int file_fd) {
    if(fiber_send_th_.joinable() || send_th_.joinable())
		return FAIL;
    fiber_send_th_ = std::move(std::thread(&ReplayChannel::ThreadProc_Fiber,this,file_fd));
	return OK;
}

void ReplayChannel::Stop(){
    if(send_th_.joinable()){
		LOG_WARN(""," Froce stop replay ...");
		thread_interrupt_ = true;
        log("set interrupt is true ok.");
		send_th_.join();
	}
    if(fiber_send_th_.joinable()){
		LOG_WARN(""," Froce stop replay ...");
		thread_interrupt_ = true;
        log("set interrupt is true ok.");
		fiber_send_th_.join();
	}
}
#if 1
void memcpy_32bit(void * dst, const void * src, const unsigned int len)
{
    if((len & 0x3)){
        printf("len is not %4 == 0\n");
        return;
    }
    uint32_t       * _dst = (      uint32_t *)dst;
    const uint32_t * _src = (const uint32_t *)src;
    /* >>2 等于 /2的2次方 等于/4 */
    const uint32_t * _end = _src + (len >> 2);

    while(_src != _end)
        *_dst++ = *_src++;  

    /* const uint32_t rem = len & 0x3; */
    /* 是否为4的整数倍 */
    /* if (!rem) */
        return;
  /* 不为整数倍时，额外处理 */
  /* const uint32_t mask = 0xFFFFFFFF << ((4 - rem) << 3);
  *_dst = (*_dst & ~mask) | (*_src & mask); */
}

int ReplayChannel::Set_Replay_Flag(unsigned int flag){
    is_replay_.store(flag ? 1 : 0, std::memory_order_relaxed);
    return 0;
}

int ReplayChannel::Set_Preview_Flag(unsigned int flag){
    is_preview_.store(flag ? 1 : 0, std::memory_order_relaxed);
    return 0;
}

int ReplayChannel::Set_Replay_Size(unsigned int replay_size){
    replay_size_.store(replay_size, std::memory_order_relaxed);
    return 0;
}

void ReplayChannel::ThreadProc(int file_fd){
    
    int ret = OK;
    /* int current_index = begin_MB; */
    int bd_num = 0;

    unsigned long capacity = send_ringbuf_->GetCapacity();
    unsigned long unit_size = send_ringbuf_->GetUnitSize();
/* ok */
    unsigned long nvme_write_count = 0;
    long mean_while,mean_while2;
    thread_interrupt_ = false;

    log("bind cpu");
    cpu_set_t cpuset;CPU_ZERO(&cpuset);CPU_SET(cpu_index_,&cpuset);
    int rc =pthread_setaffinity_np(pthread_self(),sizeof(cpu_set_t), &cpuset);
    if (rc != 0) {
	    LOG_ERROR("","Error calling pthread_setaffinity_np: %d", rc);
	}else{
    	LOG_WARN("","thread[%d] bind to cpu[%d] ",cpu_index_, sched_getcpu());
    }

    send_ringbuf_->Reset();
    nvme_queue_[0]->ReadCountReset(nvme_id_);
    last_product_count_ = nvme_queue_[0]->ReadDoneCount(nvme_id_);
    /* int current_nvme_begin = nvme_queue_[0]->ReadDoneCount(nvme_id_); */
    int current_nvme_begin = 0;
    struct timeval time_start, time_end;
	if (gettimeofday(&time_start,NULL)){
		LOG_WARN("","gettimeofday(&time_start,NULL) error--");
	} 
    log(" capacity:%d unit_size:%d pl_phyaddr_:0x%lx",capacity,unit_size,pl_phyaddr_);

    for(int i=0;i<capacity;i++){
        bd_num = filesystem_nvme_read(file_fd);
        if(bd_num == ZMFS_FILE_BD_ERROR){
            log("replay file size is too small less than %d !!!!!",capacity);
            break;
        }
        int * addr = send_ringbuf_->GetProductorAddr();
        last_product_count_ = nvme_queue_[0]->ReadDoneCount(nvme_id_);
        //log("i:%d  capacity:%d addr:0x%lx  ReadDoneCount:%d",i,capacity,addr,nvme_queue_[0]->ReadDoneCount(nvme_id_));
        for(int nvme_num=0;nvme_num < 4/2;nvme_num++){
            for(int prp_count=0; prp_count < unit_size_/2/nvme_prp_size_; prp_count++){
                /* 每次调用写入prp_size大小 */
                /* 第一个参数填入开始的扇区，扇区大小512B unit_size_/2 + prp_count*nvme_prp_size_ */
                /* unit_size/2是因为链路为一个dma搬运的数据对应的存在两个nvme中 */
                nvme_queue_[2*nvme_num]->Read((NVME_SIZE)bd_num*((unit_size_/2)/512) + (nvme_prp_size_*prp_count)/512,
                                            nvme_prp_size_/512,(int*)((long)addr+(nvme_prp_size_*prp_count)),nvme_id_);
            }
            for(int prp_count=0; prp_count < unit_size_/2/nvme_prp_size_; prp_count++){
                nvme_queue_[2*nvme_num+1]->Read((NVME_SIZE)bd_num*((unit_size_/2)/512) + (nvme_prp_size_*prp_count)/512,
                                            nvme_prp_size_/512,(int*)((long)addr+(unit_size_/2)+(nvme_prp_size_*prp_count)),nvme_id_);
            }
        }
        nvme_write_count++;
        if(nvme_write_count >= replay_size_.load(std::memory_order_relaxed)){
            log("replay_size_ is to small less than %d !!!!!!",capacity);
            break;
        }
        /* if(i % capacity == (capacity-1)) {  //大概是确保完全读nvme成功
            while(nvme_queue_[0]->ReadDoneCount(nvme_id_)/8 < i){
                int ReadDoneCount = nvme_queue_[0]->ReadDoneCount(nvme_id_);
                std::this_thread::sleep_for(std::chrono::milliseconds(50));
				gettimeofday(&time_end,NULL);
				mean_while = (time_end.tv_sec *1000 + time_end.tv_usec / 1000) - (time_start.tv_sec *1000 + time_start.tv_usec / 1000);
				log("READ nvme %ldMB done.use %ldms ReadDoneCount:%d", 4*nvme_queue_[0]->ReadDoneCount(nvme_id_)/8, mean_while,nvme_queue_[0]->ReadDoneCount(nvme_id_));
				if(mean_while > 4000)//stop infinite loop
					break;
            }
        } */
        send_ringbuf_->ProductorInc();
        /* 对于cxp项目至誉1T盘出现的回放流程卡死，进行优化，预铺逻辑进行降速，测试有效果 */
        usleep(5*1000);
    }
    unsigned int error_count = 0;
	/* while((nvme_queue_[0]->ReadDoneCount(nvme_id_) -current_nvme_begin)/8 < (capacity-1) ){
		std::this_thread::sleep_for(std::chrono::milliseconds(50));
		error_count++;
        if(error_count == 100){
            // SendEvent(event::EVENT_ERROR,event::NVME_READ_ERROR,"nvme read error.!!!!!!");
            log("ReadDoneCount:%d",nvme_queue_[0]->ReadDoneCount(nvme_id_));
            break;
        }
	} */
    gettimeofday(&time_end,NULL);
    mean_while = (time_end.tv_sec *1000 + time_end.tv_usec / 1000) - (time_start.tv_sec *1000 + time_start.tv_usec / 1000);
    log("pre read %dMB over.use time %ldms",4*nvme_queue_[0]->ReadDoneCount(nvme_id_)/8,mean_while);
    /* 预读完成 */
    /* 从nvme读到ddr 然后 从ddr发到网络上 */
#if 1
    int send_net_time = 0;
    int send_preview_count = 0;
    /* for test */
    char *temp_test = (char *)malloc(0x410000);
    char *tmp_buf   = (char *)malloc(0x400000);
    char send_buf[28] = {0};
    char preview_buf[28] = {0};
    SendHead *temp_head = (SendHead *)send_buf;
    temp_head->cmd_code = htonl(0x1ACCF0FF);
    temp_head->length = htonl(0x40000C);
    temp_head->index = htons(0x100);
    if(replay_size_.load(std::memory_order_relaxed) == 0xFFFFFFFF)
        temp_head->total_packed_num = htonl(filesystem_get_file_bd_count(file_fd));        /* 0x400000的个数 */
    else
        temp_head->total_packed_num = htonl(replay_size_.load(std::memory_order_relaxed));        /* 0x400000的个数 */
    temp_head->packed_num = 0;              /* 发送过程中更新 */
    temp_head->Byte = htonl(filesystem_get_file_size(file_fd));                    /* 字节数 */

    SendHead *preview_head = (SendHead *)preview_buf;
    preview_head->cmd_code = htonl(0x1ACCF0FF);
    preview_head->length = htonl(0x40000C);
    preview_head->index = htons(0x100);
    preview_head->total_packed_num = 0xFFFFFFFF;        /* 0x400000的个数 */
    preview_head->packed_num = 0;              /* 发送过程中更新 */
    preview_head->Byte = 0x400000;
    double speed ,speed_start,speed_end;
    struct timeval test_time_start, test_time_end ,test_time_end2;
    //log("1. for test BUS error agument init");
    if(nvme_write_count <= 0){
        log("this file has no data nvme_write_count:%d packed_num:%d",nvme_write_count,temp_head->total_packed_num);
        return ;
    }
    while(!thread_interrupt_){
        int * send_addr = send_ringbuf_->GetConsumerAddr(); /*socket发送地址*/
        int * read_addr = send_ringbuf_->GetProductorAddr();/*read nvme 地址*/
        //log("send_addr:0x%llx read_addr:0x%llx",(unsigned long)send_addr,(unsigned long)read_addr);
        int * vir1addr = vir_ps1_ + ((unsigned long)send_addr - pl_phyaddr_)/4;/*ps访问的pl_ddr地址*/
        int * vir2addr = vir_ps2_ + ((unsigned long)send_addr - pl_phyaddr_)/4;
        //log("vir1addr:0x%llx vir2addr:0x%llx",(unsigned long)vir1addr,(unsigned long)vir2addr);
        if(is_replay_.load(std::memory_order_relaxed)){
            temp_head->packed_num = htonl(send_net_time);
            /* gettimeofday(&test_time_start,NULL); */
            send_socket_->Send((const char*)send_buf,0x1C);
            /* test 10G net speed */

            /* memcpy(temp_test,tmp_buf,0x400000);
            gettimeofday(&test_time_end,NULL);
            send_socket_->Send((const char*)temp_test,0x400000); */
            /* send_socket_->Send((const char*)temp_test+0x200000,0x200000); */

            send_socket_->Send((const char*)vir1addr,0x200000);
            send_socket_->Send((const char*)vir2addr,0x200000);

            /* test memcpy speed */
            /* memcpy(temp_test,send_buf,0x1C);
            memcpy(temp_test+0x1C,vir1addr,0x200000);
            memcpy(temp_test+0x20001C,vir2addr,0x200000); */
            
            /* send_socket_->Send((const char*)temp_test,0x40001C); */
            gettimeofday(&test_time_end2,NULL);
            /* mean_while = (test_time_end.tv_sec *1000 + test_time_end.tv_usec / 1000) - (test_time_start.tv_sec *1000 + test_time_start.tv_usec / 1000);
            mean_while2 = (test_time_end2.tv_sec *1000 + test_time_end2.tv_usec / 1000) - (test_time_end.tv_sec *1000 + test_time_end.tv_usec / 1000);
            SLOGI("pl to ps used time:%ums !!!!! ps to net send used time:%ums ",mean_while,mean_while2); */
            
            /* send_net_time++; */
        }else{
            usleep(25*1000);
        }
        if(is_preview_.load(std::memory_order_relaxed) && (send_net_time%5 == 0)){
            preview_head->packed_num = htonl(send_preview_count);
            preview_socket_->Send((const char*)preview_head,0x1C);
            preview_socket_->Send((const char*)vir1addr,0x200000);
            preview_socket_->Send((const char*)vir2addr,0x200000);
            send_preview_count++;
        }
        send_ringbuf_->ConsumerInc();
        /* memcpy(temp_test,send_buf,0x1C);
        memcpy(temp_test+0x1C,vir1addr,0x200000);
        memcpy(temp_test+0x20001C,vir2addr,0x200000); */
        /* send_socket_->Send((const char*)temp_test,0x40001C); */
        /* 测试下来耗时66ms左右 耗时太高，限制了发送的速率，需要优化 */
        /* gettimeofday(&test_time_end,NULL); */
        /* mean_while = (test_time_end.tv_sec *1000 + test_time_end.tv_usec / 1000) - (test_time_start.tv_sec *1000 + test_time_start.tv_usec / 1000); */
        /* log("three send used time : %dms",mean_while); */
        /* memcpy(send_buf+0x1C,vir1addr,0x200000);
        memcpy(send_buf+0x20001C,vir2addr,0x200000);
        send_socket_->Send((const char*)send_buf,0x40001C); */
        /* temp_head->packed_num = htonl(send_net_time); */
        send_net_time++;
        if(replay_size_.load(std::memory_order_relaxed) <= (unsigned int)send_net_time){
            /* nvme_write_count-- ;
            if(nvme_write_count == 0){
                log("replay_size_ <= capacity: %d",capacity);
                break;
            } */
            log("replay_size_:%u is over",replay_size_.load(std::memory_order_relaxed));
            break;  /* BD 回放完成,回放预读的数据 */
        }
        bd_num = filesystem_nvme_read(file_fd);
        if(bd_num == ZMFS_FILE_BD_ERROR){
            nvme_write_count-- ;
            if(nvme_write_count <= 0){
                log("bd_num == ZMFS_FILE_BD_ERROR capacity:%d",capacity);
                break;
            }
            continue;  /* BD 回放完成,回放预读的数据 */
        }
        for(int nvme_num=0;nvme_num < 4/2;nvme_num++){
            for(int prp_count=0; prp_count < unit_size_/2/nvme_prp_size_; prp_count++){
                /* 每次调用写入prp_size大小 */
                /* 第一个参数填入开始的扇区，扇区大小512B unit_size_/2 + prp_count*nvme_prp_size_ */
                /* unit_size/2是因为链路为一个dma搬运的数据对应的存在两个nvme中 */
                nvme_queue_[2*nvme_num]->Read((NVME_SIZE)bd_num*((unit_size_/2)/512) + (nvme_prp_size_*prp_count)/512,
                                            nvme_prp_size_/512,(int*)((long)read_addr+(nvme_prp_size_*prp_count)),nvme_id_);
            }
            for(int prp_count=0; prp_count < unit_size_/2/nvme_prp_size_; prp_count++){
                nvme_queue_[2*nvme_num+1]->Read((NVME_SIZE)bd_num*((unit_size_/2)/512) + (nvme_prp_size_*prp_count)/512,
                                            nvme_prp_size_/512,(int*)((long)read_addr+(unit_size_/2)+(nvme_prp_size_*prp_count)),nvme_id_);
            }
        }
        send_ringbuf_->ProductorInc();
        /* send_ringbuf_->ConsumerInc(); */
        /* SLOGI("index[%d] bd_num:%d SQ_Waiting:0x%x SQ_Speace:0x%x \n",index_,bd_num,nvme_queue_[0]->Get_SQ_Waiting(),nvme_queue_[0]->Get_SQ_Speace()); */
        if(!(send_net_time % 50))
        {
            if (gettimeofday(&time_end,NULL)){
                printf("[%s-%d]gettimeofday(&time_start,NULL) error-- \n", __func__, __LINE__);
            }
            mean_while = (time_end.tv_sec *1000 + time_end.tv_usec / 1000) - (time_start.tv_sec *1000 + time_start.tv_usec / 1000);
            if(is_replay_.load(std::memory_order_relaxed)){
                printf("replay -200MB use %ld ms.speed:%.2fMB/s --(%d)\n",mean_while,(float)200*1000/mean_while, send_net_time);
            }else if(is_preview_.load(std::memory_order_relaxed)){
                printf("preview -200MB use %ld ms.speed:%.2fMB/s --(%d)\n",mean_while,(float)40*1000/mean_while, send_preview_count);
            }
            memcpy(&time_start, &time_end, sizeof(struct timeval));
        }

        if(nvme_write_count<=0){break;}     /* 回放完成 */
    }
#endif
    log("channel %d replay over.",index_);
}
#else
void ReplayChannel::ThreadProc(int begin_MB, int replay_num){
    log("begin_pos:%d,replayMB:%d",begin_MB,replay_num*8);
    
    int ret = OK;
    int current_index = begin_MB;
    long mean_while;
    thread_interrupt_ = false;
    cpu_set_t cpuset;CPU_ZERO(&cpuset);CPU_SET(cpu_index_,&cpuset);
    int rc =pthread_setaffinity_np(pthread_self(),sizeof(cpu_set_t), &cpuset);
    if (rc != 0) {
	    LOG_ERROR("","Error calling pthread_setaffinity_np: %d", rc);
	}else{
    	LOG_WARN("","thread[%d] bind to cpu[%d] ",cpu_index_, sched_getcpu());
    }
    send_ringbuf_->Reset();
    nvme_queue_[0]->ReadCountReset(nvme_id_);
    /*1.预读一个buf*/
    last_product_count_ = nvme_queue_[0]->ReadDoneCount(nvme_id_);
    int current_nvme_begin = nvme_queue_[0]->ReadDoneCount(nvme_id_);
    struct timeval time_start, time_end;
	if (gettimeofday(&time_start,NULL)){
		LOG_WARN("","gettimeofday(&time_start,NULL) error--")
	} 
    for(int i=0;i<send_ringbuf_->GetCapacity();i++){
        int * addr = send_ringbuf_->GetProductorAddr();
        nvme_queue_[0]->Read(((NVME_SIZE)(nvme_begin_sector_ + current_index))*NvmeCmdQueue::MAX_TRANS_SECTOR,NvmeCmdQueue::MAX_TRANS_SECTOR,addr,nvme_id_);
        nvme_queue_[1]->Read(((NVME_SIZE)(nvme_begin_sector_ + current_index))*NvmeCmdQueue::MAX_TRANS_SECTOR,NvmeCmdQueue::MAX_TRANS_SECTOR,(int*)((long)addr + 0x200000),nvme_id_);
        nvme_queue_[2]->Read(((NVME_SIZE)(nvme_begin_sector_ + current_index))*NvmeCmdQueue::MAX_TRANS_SECTOR,NvmeCmdQueue::MAX_TRANS_SECTOR,addr,nvme_id_);
        nvme_queue_[3]->Read(((NVME_SIZE)(nvme_begin_sector_ + current_index))*NvmeCmdQueue::MAX_TRANS_SECTOR,NvmeCmdQueue::MAX_TRANS_SECTOR,(int*)((long)addr + 0x200000),nvme_id_);
        current_index++;
        if(i % 128 == 127) { /* 大概是确保完全读nvme成功 */
            while((nvme_queue_[0]->ReadDoneCount(nvme_id_)-current_nvme_begin) < i){
                std::this_thread::sleep_for(std::chrono::milliseconds(50));
				gettimeofday(&time_end,NULL);
				mean_while = (time_end.tv_sec *1000 + time_end.tv_usec / 1000) - (time_start.tv_sec *1000 + time_start.tv_usec / 1000);
				log("READ nvme %ldMB done.use %ldms", 8*(nvme_queue_[0]->ReadDoneCount(nvme_id_)-current_nvme_begin), mean_while);
				if(mean_while > 4000)//stop infinite loop
					break;
            }
        }
        send_ringbuf_->ProductorInc();
    }
    unsigned int error_count = 0;
	while((nvme_queue_[0]->ReadDoneCount(nvme_id_) -current_nvme_begin) < send_ringbuf_->GetCapacity() ){
		std::this_thread::sleep_for(std::chrono::milliseconds(50));
		error_count++;
        if(error_count == 100){
            SendEvent(event::EVENT_ERROR,event::NVME_READ_ERROR,"nvme read error.!!!!!!");
            break;
        }
	}
    gettimeofday(&time_end,NULL);
    mean_while = (time_end.tv_sec *1000 + time_end.tv_usec / 1000) - (time_start.tv_sec *1000 + time_start.tv_usec / 1000);
    log("pre read %dMB over.use time %ldms",send_ringbuf_->GetCapacity()*8,mean_while);
    /* 预读完成 */
    /* 从nvme读到ddr 然后 从ddr发到网络上 */

    int send_net_time = 0;
    double speed ,speed_start,speed_end;
    while(!thread_interrupt_){
        int * send_addr = send_ringbuf_->GetConsumerAddr(); /*socket发送地址*/
        int * read_addr = send_ringbuf_->GetProductorAddr();/*read nvme 地址*/
        int * vir1addr = vir_ps1_ + ((unsigned long)send_addr - pl_phyaddr_)/4;/*ps访问的pl_ddr地址*/
        int * vir2addr = vir_ps2_ + ((unsigned long)send_addr - pl_phyaddr_)/4;
        send_socket_->Send((const char*)vir1addr,0x400000);  /*9010发上位机*/
        send_socket_->Send((const char*)vir2addr,0x400000);
        nvme_queue_[0]->Read(((NVME_SIZE)(nvme_begin_sector_ + current_index))*NvmeCmdQueue::MAX_TRANS_SECTOR,NvmeCmdQueue::MAX_TRANS_SECTOR,read_addr,nvme_id_);
        nvme_queue_[1]->Read(((NVME_SIZE)(nvme_begin_sector_ + current_index))*NvmeCmdQueue::MAX_TRANS_SECTOR,NvmeCmdQueue::MAX_TRANS_SECTOR,(int*)((long)read_addr + 0x200000),nvme_id_);
        nvme_queue_[2]->Read(((NVME_SIZE)(nvme_begin_sector_ + current_index))*NvmeCmdQueue::MAX_TRANS_SECTOR,NvmeCmdQueue::MAX_TRANS_SECTOR,read_addr,nvme_id_);
        nvme_queue_[3]->Read(((NVME_SIZE)(nvme_begin_sector_ + current_index))*NvmeCmdQueue::MAX_TRANS_SECTOR,NvmeCmdQueue::MAX_TRANS_SECTOR,(int*)((long)read_addr + 0x200000),nvme_id_);
        current_index++;
        if(current_index>=nvme_total_sector_){current_index=nvme_begin_sector_;}
        send_ringbuf_->ProductorInc();
        send_ringbuf_->ConsumerInc();
        replay_num-- ;

        send_net_time++;
        if(!(send_net_time % 25))
        {
            if (gettimeofday(&time_end,NULL)){
                printf("[%s-%d]gettimeofday(&time_start,NULL) error-- \n", __func__, __LINE__);
            }
            mean_while = (time_end.tv_sec *1000 + time_end.tv_usec / 1000) - (time_start.tv_sec *1000 + time_start.tv_usec / 1000);
            printf("-100MB use %ld ms.speed:%.2fMB/s --(%d-%d)\n",mean_while,(float)200*1000/mean_while, replay_num, send_net_time);
            memcpy(&time_start, &time_end, sizeof(struct timeval));
        }


        if(replay_num<=0){break;}/*回放完成*/
    }
    log("channel %d replay over.",index_);
}
#endif
void ReplayChannel::ThreadProc_Fiber(int file_fd){
    int ret = OK,inc=0;
    int bd_num = 0;
    unsigned int replay_total = replay_size_.load(std::memory_order_relaxed);
    unsigned int replay_queued = 0;
    unsigned int replay_sent = 0;
    unsigned int last_report_replay_sent = 0;
    unsigned long capacity = send_ringbuf_->GetCapacity();
    unsigned long unit_size = send_ringbuf_->GetUnitSize();
    long mean_while;
    long report_while;
    thread_interrupt_ = false;
    log("fiber replay file_fd:%d replay_size_bd:%u replay_size_mb:%u capacity:%lu unit_size:%lu",
        file_fd, replay_total, replay_total*4, capacity, unit_size);
    cpu_set_t cpuset;CPU_ZERO(&cpuset);CPU_SET(cpu_index_,&cpuset);
    int rc =pthread_setaffinity_np(pthread_self(),sizeof(cpu_set_t), &cpuset);
    if (rc != 0) {
	    LOG_ERROR("","Error calling pthread_setaffinity_np: %d", rc);
	}else{
    	LOG_WARN("","thread[%d] bind to cpu[%d] ",cpu_index_, sched_getcpu());
    }
    send_ringbuf_->Reset();

    send_dma_0->ResetDma();
    dma_info_packet info;
    memset(&info,0,sizeof(info));
    info.addr_entry = pl_phyaddr_&0xFFFFFFFF;
    info.entry_num = pl_ddr_size_/0x1000;
    info.entry_length = 0x1000;
    log("3 . dma_info ok addr:0x%lx len:0x%x num:%d", info.addr_entry, info.entry_length, info.entry_num);

    nvme_queue_[0]->ReadCountReset(nvme_id_);
    last_dma_count_ = 0;
    /*1.预读一个buf*/
    struct timeval time_start, time_end;
	if (gettimeofday(&time_start,NULL)){
		LOG_WARN("","gettimeofday(&time_start,NULL) error--")
	} 
    for(unsigned long i=0;i<capacity;i++){
        bd_num = filesystem_nvme_read(file_fd);
        if(bd_num == ZMFS_FILE_BD_ERROR){
            log("[fiber] replay file size is too small less than %lu bd",capacity);
            replay_total = replay_queued;
            break;
        }
        int * addr = send_ringbuf_->GetProductorAddr();
        last_product_count_ = nvme_queue_[0]->ReadDoneCount(nvme_id_);
        for(int nvme_num=0; nvme_num < 4/2; nvme_num++){
            for(int prp_count=0; prp_count < unit_size_/2/nvme_prp_size_; prp_count++){
                nvme_queue_[2*nvme_num]->Read((NVME_SIZE)bd_num*((unit_size_/2)/512) + (nvme_prp_size_*prp_count)/512,
                                            nvme_prp_size_/512,(int*)((long)addr+(nvme_prp_size_*prp_count)),nvme_id_);
            }
            for(int prp_count=0; prp_count < unit_size_/2/nvme_prp_size_; prp_count++){
                nvme_queue_[2*nvme_num+1]->Read((NVME_SIZE)bd_num*((unit_size_/2)/512) + (nvme_prp_size_*prp_count)/512,
                                            nvme_prp_size_/512,(int*)((long)addr+(unit_size_/2)+(nvme_prp_size_*prp_count)),nvme_id_);
            }
        }
        replay_queued++;
        send_ringbuf_->ProductorInc();
        if(replay_queued >= replay_total){
            break;
        }
        usleep(5*1000);
    }
    if(replay_queued == 0){
        log("[fiber] this file has no data");
        return;
    }
    gettimeofday(&time_end,NULL);
    mean_while = (time_end.tv_sec *1000 + time_end.tv_usec / 1000) - (time_start.tv_sec *1000 + time_start.tv_usec / 1000);
    log("pre read %u/%uMB over.use time %ldms",replay_queued*4,replay_total*4,mean_while);
    /* 预读完成 */

    log("[fiber] app_code mode: one txdma sends replay plddr 0x%lx", pl_phyaddr_);
    send_dma_0->SendDmaInfo(&info);/* start cyc dma */
    struct timeval report_start, report_end;
    gettimeofday(&report_start,NULL);

    while(!thread_interrupt_){
        ret = send_dma_0->SelectBlock();
        if(ret){
            int now_dma_count = send_dma_0->GetSendCount();
            inc = now_dma_count - last_dma_count_;
            last_dma_count_ = now_dma_count;
            for(int i=0;(i<inc) && (replay_sent < replay_total);i++){
                send_ringbuf_->ConsumerInc();
                if(replay_queued < replay_total){
                    bd_num = filesystem_nvme_read(file_fd);
                    if(bd_num == ZMFS_FILE_BD_ERROR){
                        replay_total = replay_sent;
                    }else{
                        int * read_addr = send_ringbuf_->GetProductorAddr();
                        for(int nvme_num=0; nvme_num < 4/2; nvme_num++){
                            for(int prp_count=0; prp_count < unit_size_/2/nvme_prp_size_; prp_count++){
                                nvme_queue_[2*nvme_num]->Read((NVME_SIZE)bd_num*((unit_size_/2)/512) + (nvme_prp_size_*prp_count)/512,
                                                            nvme_prp_size_/512,(int*)((long)read_addr+(nvme_prp_size_*prp_count)),nvme_id_);
                            }
                            for(int prp_count=0; prp_count < unit_size_/2/nvme_prp_size_; prp_count++){
                                nvme_queue_[2*nvme_num+1]->Read((NVME_SIZE)bd_num*((unit_size_/2)/512) + (nvme_prp_size_*prp_count)/512,
                                                            nvme_prp_size_/512,(int*)((long)read_addr+(unit_size_/2)+(nvme_prp_size_*prp_count)),nvme_id_);
                            }
                        }
                        send_ringbuf_->ProductorInc();
                        replay_queued++;
                    }
                }
                replay_sent++;
            }
            gettimeofday(&report_end,NULL);
            report_while = (report_end.tv_sec *1000 + report_end.tv_usec / 1000) - (report_start.tv_sec *1000 + report_start.tv_usec / 1000);
            if(report_while >= 1000){
                unsigned int report_inc = replay_sent - last_report_replay_sent;
                float replay_speed = (report_while > 0) ? ((float)report_inc * 4.0f * 1000.0f / (float)report_while) : 0.0f;
                log("fiber replay:%d/%dMB remain:%dMB speed:%.2fMB/s",
                    replay_sent * 4, replay_total * 4, (replay_total - replay_sent) * 4, replay_speed);
                last_report_replay_sent = replay_sent;
                memcpy(&report_start,&report_end,sizeof(timeval));
            }

            if(replay_sent>=replay_total){break;}/*回放完成*/
        }
    }
    send_dma_0->StopDma();/* stop cyc dma */
    log("channel %d replay over.",index_);
}

} /*namespace mode*/
