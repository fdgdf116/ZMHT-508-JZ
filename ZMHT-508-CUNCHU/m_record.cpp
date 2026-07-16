#include "m_record.h"
#include "common.h"
#include "logger.h"
#include "x_hardware.h"
#include "x_info.h"
#include "h_fpga.h"
#include "n_event.h"
#include "log.h"

namespace mode {
extern "C"{
#include "filesystem.h"
}

pthread_mutex_t  bd_mutex_lock;

RecordChannel::RecordChannel(int index,int nvme_id,NvmeCmdQueue** ncq,unsigned int bd_count){
    recv_ringbuf_ = nullptr;
    nvme_queue_ = ncq;
    dma0_ = dma1_ = nullptr;
    nvme_id_ = nvme_id;
    index_ = index;
    cpu_index_ = CPU_NUMS - ((index%4) +1);
    viraddr_base_=nullptr;
    nvme_id_=0;
    dma_count_ = 0;
    is_record_ = 0;
    file_fd_ = -1;
    BD_COUNT = bd_count;
    log("index_:%d ",index_);
}
RecordChannel::~RecordChannel(){
    UnMapAddrPhy2Vir(viraddr_base_,ddr_size_);
    if(recv_ringbuf_){ delete recv_ringbuf_; }
}
int RecordChannel::Init(){
    int ret=0, begin_GB=0, size_GB=0;
    string path = "/system/hardware/channel/index_" + to_string(index_);
    ret = HardwareXml::GetInstance()->GetAttributeByInt(path.data(), "beginGB", &begin_GB);
	ret |= HardwareXml::GetInstance()->GetAttributeByInt(path.data(), "sizeGB", &size_GB);
	if(ret) { /* 2个通道 begin~size : 分别为 0~1800 0~1800 */
        SendEvent(event::EVENT_ERROR,event::XML_NO_FOUND,"get xml info error.!!!!!!");
		log("get nvme size error.!!!!!!!");
	}
    /* nvme_begin_sector_ = begin_GB*1000;
	nvme_total_sector_ = size_GB*1000; */
    ret =0;
    ret = HardwareXml::GetInstance()->GetAttributeByInt64(path.data(), "pl_w_addr", &pl_phyaddr_); /*Ps侧需要访问内存的物理地址*/
	ret |= HardwareXml::GetInstance()->GetAttributeByInt64(path.data(), "ps_w_addr", &ps_phyaddr_);
    ret |= HardwareXml::GetInstance()->GetAttributeByInt64(path.data(), "ddr_size", &ddr_size_);    /*内存大小*/
    ret |= HardwareXml::GetInstance()->GetAttributeByInt(path.data(), "unit_size", &unit_size_);
    /* 获取hardware.xml中设置的prp_list */
    ret |= HardwareXml::GetInstance()->GetAttributeByInt("/system/hardware/nvme_prp_size", "prp_size", &nvme_prp_size_);
	if(ret) { /* ps look pl_ddr addr */
        SendEvent(event::EVENT_ERROR,event::XML_NO_FOUND,"get xml info error.!!!!!!");
		log("get ps look ddr error.!!!!!!!");
	}
    recv_ringbuf_ = new FpgaBuf((int*)pl_phyaddr_,(long long)ddr_size_,unit_size_);
    // log("%#lx,%#lx,%#x",pl_phyaddr_,ps_phyaddr_,unit_size_);
    recv_ringbuf_->Reset();
    /* dma0_ = new Sgdma(index_,Sgdma::S2MM);
	dma0_->Init();
    dma0_->SetDmaMode(index_,pl_phyaddr_); */
    /* dma1_->Init(); */
    /* pl_phyaddr_:0x100000000,0x140000000    size:0x10000000=1G unit_size=0x200000=2MB */
    /* int * addr = MapAddrPhy2Vir(ps_phyaddr_,ddr_size_);
    viraddr_base_ = addr; */
    return OK;
}
int RecordChannel::Start(int fd){
    if(recv_th_.joinable()) {return FAIL;}
    /* current_start_ = beginMB;
	current_size_ = sizeMB;
    if((current_size_ < 4) || (current_start_ >= nvme_total_sector_) ) {
        SendEvent(event::EVENT_ERROR,event::SPAPE_FULL,"nvme no space.!!!!!!");
		log("size %dMB too small", sizeMB);
		return FAIL;
	} */
    is_record_ = 0;
    file_fd_ = -1;

    std::packaged_task<int(int)> task([this](int fd)->int{return RecordChannel::OneFileProc(fd);});
    fur_ = task.get_future();
    std::thread tmp(std::move(task), fd);
	recv_th_ = std::move(tmp);
    return OK;
}
int RecordChannel::Stop(){
    int file_size = 0;
    if(recv_th_.joinable()) {
		thread_interrupt_ = true;
    }
    return file_size;
}
int RecordChannel::is_Stop(){
    if(recv_th_.joinable()) {
        recv_th_.join();
        log(" ch[%d] stop record ... ",index_);
    }
    return 0;
}
int RecordChannel::GetDmaRecvCount()
{
    if(recv_th_.joinable()){
        return dma_count_;
    }
    return -1;
}
int RecordChannel::Set_record_flag_(int file_fd){
    is_record_ = 1;
    file_fd_ = file_fd;
    return 0;
}
int RecordChannel::Get_Record_thread_is_alive(){
    if(dma0_ == nullptr){
        return 0;
    }else{
        return 1;
    }
}
int RecordChannel::OneFileProc(int fd){
    int inc = 0;thread_interrupt_ = false;
    unsigned int bd_num = 0;
    dma_count_ = 0;

    timespec start ={0},end ={0},t_start ={0},t_end ={0};
    int one_sec_time_ms = 1000;

   /*  cpu_set_t cpuset;CPU_ZERO(&cpuset);CPU_SET(cpu_index_,&cpuset);
    int rc =pthread_setaffinity_np(pthread_self(),sizeof(cpu_set_t), &cpuset);
    if (rc != 0) {
	    LOG_ERROR("","Error calling pthread_setaffinity_np: %d", rc);
	} else {
    	log("thread[%d] bind to cpu[%d] ",index_,sched_getcpu());
    } */
    if( dma0_ == nullptr ) {
        dma0_ = new Sgdma(index_,Sgdma::S2MM);
	    dma0_->Init();
        dma0_->SetDmaMode(index_,pl_phyaddr_);
    }
	recv_ringbuf_->Reset();
    dma_info_packet info;

    info.addr_entry   = pl_phyaddr_&0xFFFFFFFF;
    info.entry_num    = ddr_size_/0x1000;
    info.entry_length = 0x1000;

    /* TODO 多个线程可能先后开始采集，使用相同的计数，可以在外部同时重置，或者nvmeid可以正常工作？使用不同的计数？ */
    int last_nvme_count = 0;
    int last_dma_count = dma0_->GetRecvCount();
    int nvme_write_count = 0;
    dma0_->SendDmaInfo(&info);
    int dma_err_cnt = 0;
    //log("unit_size_%d  nvme_prp_size_:%d ",unit_size_,nvme_prp_size_);
    while( !thread_interrupt_ ) {
        int ret = dma0_->SelectBlock();
        if(ret>0) {
            // printf("########################2\n\r");
            // continue;
            dma_count_ = dma0_->GetRecvCount();
            inc = dma_count_ - last_dma_count;
            last_dma_count = dma_count_;

            if((is_record_ == 0) || (file_fd_ == -1)){
                // 没有进入记录状态，只是为了做记录前预览工作，启动DMA
                inc = 0;
            }
            /* 从记录前预览跳至记录中预览，recv_ringbuf_的生产消费管理与DMA的实际生产地址有偏差 */
            /* 两种方案，1、在出现上述情况时，根据中断计算地址，同步recv_ringbuf_的生产消费管理，2、在开始记录时，等待中断地址到达初始地址开始记录 */
            if(is_record_ == 1){
                int temp_count = (dma_count_ - 1) % recv_ringbuf_->GetCapacity();
                recv_ringbuf_->ProductorInc(temp_count);
                recv_ringbuf_->ConsumerInc(temp_count);
                is_record_ = 2;
                //log("is_record_:%d Productor:0x%lx dma_count_:%d",is_record_,recv_ringbuf_->GetProductorAddr(),dma_count_);
            }

            clock_gettime(CLOCK_REALTIME,&start);
            for(int i=0;i<inc;i++) {
                /* 默认一个中断4MB大小,对于每个盘bd大小为1MB */
                pthread_mutex_lock(&bd_mutex_lock);
                int * addr = recv_ringbuf_->GetProductorAddr();
                bd_num= filesystem_get_bd_num(file_fd_);
                if(bd_num == ZMFS_FILE_BD_ERROR){
                    SendEvent(event::EVENT_ERROR,event::SPAPE_FULL,"nvme no space.!!!!!!");
                    log("nvme no space.!!!!!!");
                    pthread_mutex_unlock(&bd_mutex_lock);
                    break;
                }
                /* clock_gettime(CLOCK_REALTIME,&t_start); */
                for(int nvme_num=0;nvme_num < 4/2;nvme_num++){
                    for(int prp_count=0; prp_count < (unit_size_/2)/nvme_prp_size_; prp_count++){
                        /* 每次调用写入prp_size大小 */
                        /* 第一个参数填入开始的扇区，扇区大小512B unit_size_/2 + prp_count*nvme_prp_size_ */
                        /* unit_size/2是因为链路为一个ddr的数据对应的存在两个nvme中 */
                        nvme_queue_[2*nvme_num]->Write((NVME_SIZE)bd_num*((unit_size_/2)/512) + (nvme_prp_size_*prp_count)/512,
                                                    nvme_prp_size_/512,(int*)((long)addr+(nvme_prp_size_*prp_count)),nvme_id_);
                    }
                    for(int prp_count=0; prp_count < (unit_size_/2)/nvme_prp_size_; prp_count++){
                        nvme_queue_[2*nvme_num+1]->Write((NVME_SIZE)bd_num*((unit_size_/2)/512) + (nvme_prp_size_*prp_count)/512,
                                                    nvme_prp_size_/512,(int*)((long)addr+(unit_size_/2)+(nvme_prp_size_*prp_count)),nvme_id_);
                    }
                }
                /* clock_gettime(CLOCK_REALTIME,&t_end); */
                nvme_write_count = nvme_queue_[0]->get_Write_count_num(nvme_id_);
                ret = filesystem_nvme_write(file_fd_, bd_num,BD_SIZE);
                pthread_mutex_unlock(&bd_mutex_lock);
                if(ret != 0){
                    log("filesystem_nvme_write error ret:%d!",ret);
                }
                recv_ringbuf_->ProductorInc();
                /* if(bd_num == ZMFS_FILE_BD_ERROR){ */
                if(bd_num > BD_COUNT){
                    SendEvent(event::EVENT_ERROR,event::SPAPE_FULL,"nvme no space.!!!!!!");
                    log("nvme no space.!!!!!!");
                    break;
                }
                usleep(1);
            }
            if(1){
                clock_gettime(CLOCK_REALTIME,&end);
                /* SLOGI("index[%d] inc:%d bd_num:%d dma_count_:%d one_sec_time_ns:%ld SQ_Waiting:0x%x SQ_Speace:0x%x \n",
                index_,inc,bd_num,dma_count_,diff_timespec(&end,&start),nvme_queue_[0]->Get_SQ_Waiting(),nvme_queue_[0]->Get_SQ_Speace()); */
            }
            if(bd_num == ZMFS_FILE_BD_ERROR){
                break;
            }
        }
    }
    /* 一次文件存储完成之后的收尾操作 */
    dma0_->StopDma();
    delete dma0_;
    dma0_ = nullptr;
    dma_count_ = 0;
    while(1) {
        int nvme1 = nvme_queue_[0]->WriteDoneCount(nvme_id_);
        if(nvme1==last_nvme_count){
            break;
        }
        last_nvme_count=nvme1;
        this_thread::sleep_for(chrono::milliseconds(80));
    }
    //log("Record is over!");
    return nvme_write_count;/*总存储了多少2MB*/
}

} /*namespace mode*/