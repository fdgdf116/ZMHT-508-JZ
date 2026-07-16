#include "m_preview.h"

#define XRMMAP_DRV_MAGIC 'M'
#define XRMMAP_IOC_SET_PHYBASE_ADDR		_IOR(XRMMAP_DRV_MAGIC, 0x01,uint64_t)
#define XRMMAP_IOC_CACHE_INVALIDATE  	_IOR(XRMMAP_DRV_MAGIC, 0x02,unsigned int)

namespace mode {

PreviewChannel::PreviewChannel() {
    input_=nullptr;
    index_ = 0;
}
PreviewChannel::~PreviewChannel(){
    if(input_){
        delete input_;
        input_=nullptr;
    }
}
int PreviewChannel::Init(Relink * send_socket,RecordChannel ** record_channel) {
    int ret=0;
    send_socket_ = send_socket;
    if(record_channel == NULL){
        log("record_channel is NULL not init PreviewChannel");
        return -1;
    }
    record_ = record_channel;
    for(int i=0;i<8;i++){
        string path = "/system/hardware/channel/index_" + to_string(i);
        ret = HardwareXml::GetInstance()->GetAttributeByInt64(path.data(), "pl_w_addr", &pl_phyaddr_); /*Ps侧需要访问内存的物理地址*/
        ret |= HardwareXml::GetInstance()->GetAttributeByInt64(path.data(), "ps_w_addr", &ps_phyaddr_);
        ret |= HardwareXml::GetInstance()->GetAttributeByInt64(path.data(), "ddr_size", &ddr_size_);    /*内存大小*/
        ret |= HardwareXml::GetInstance()->GetAttributeByInt(path.data(), "unit_size", &unit_size_);
        if(ret){
            SendEvent(event::EVENT_ERROR,event::XML_NO_FOUND,"get xml info error.!!!!!!");
            log("get ps look ddr error.!!!!!!!");
        }
        viraddr_base_1_[i] = MapAddrPhy2Vir(ps_phyaddr_,ddr_size_);
        viraddr_base_2_[i] = MapAddrPhy2Vir(ps_phyaddr_,ddr_size_);
    
        int fd = open("/dev/xrmmap_drv",O_RDWR);
        if(fd<0){
            printf("open /dev/xrmmap_drv fail \n");
            return -1;
        }
        printf("--xrmmap_drv--ps_phyaddr_:0x%llx -ddr_size_:0x%llx ---\n", ps_phyaddr_, ddr_size_);
        ret = ioctl(fd,XRMMAP_IOC_SET_PHYBASE_ADDR,ps_phyaddr_);
        if(ret < 0)
        {
            close(fd);
            printf("-ioctl XRMMAP_IOC_SET_PHYBASE_ADDR error--\n");
            return -1;
        }

        viraddr_base_1_[i] = (int *)mmap(NULL,ddr_size_,PROT_READ|PROT_WRITE,MAP_SHARED,fd,0);
        if(viraddr_base_1_[i] == MAP_FAILED){
            perror("-----mmap-------\n");
            close(fd);
            return -1;
        }

        printf("--xrmmap_drv--ps_phyaddr_:0x%llx -ddr_size_:0x%llx ---\n", ps_phyaddr_, ddr_size_);
        ret = ioctl(fd,XRMMAP_IOC_SET_PHYBASE_ADDR,ps_phyaddr_+0x100000000);
        if(ret < 0)
        {
            close(fd);
            printf("-ioctl XRMMAP_IOC_SET_PHYBASE_ADDR error--\n");
            return -1;
        }
        viraddr_base_2_[i] = (int *)mmap(NULL,ddr_size_,PROT_READ|PROT_WRITE,MAP_SHARED,fd,0);
        if(viraddr_base_2_[i] == MAP_FAILED){
            perror("-----mmap-------\n");
            close(fd);
            return -1;
        }
        close(fd);
    }
    /* viraddr_base_ = MapAddrPhy2Vir(0,0x10000000);
    int * vir_addr = MapAddrPhy2Vir((unsigned long)0xa0000000,0x10000);
    input_ = new InputInterface(vir_addr);
    input_->SoftReset();
    for (int i = 0; i < 8; ++i) {
        input_->SetOtherReg(i);     //配置寄存器
    } */
    return 0;  
}
void PreviewChannel::Start()    {
    if(preview_thread_.joinable()) { return; }
    preview_thread_ = std::move(std::thread(&PreviewChannel::PreviewProc,this));
    return ;
}
void PreviewChannel::Stop() {
    if(preview_thread_.joinable()) {
		thread_interrupt_ = true;
        preview_thread_.join();
    }
}
int  PreviewChannel::Set_preview_channel(int channel_num){
    index_ = channel_num;
    return 0;
}

void PreviewChannel::PreviewProc(){

    sleep(2);           /* 等待记录线程启动 */
    /* index_ = 1; */         /* for test */
    int ret = 0;
    int send_time = 0;
    thread_interrupt_ = false;
    char temp_buf[4096] = {0};
    char send_buf[28] = {0};
    SendHead *temp_head = (SendHead *)send_buf;
    temp_head->cmd_code = htonl(0x1ACCF0FF);
    temp_head->length = htonl(0x40000C);
    temp_head->index = htons(0x100);
    temp_head->total_packed_num = 0xFFFFFFFF;        /* 0x400000的个数 */
    temp_head->packed_num = 0;                       /* 发送过程中更新 */
    temp_head->Byte = 0x400000;                    /* 字节数 */
    /* int save_fd_ = open("./test_preview_data.raw",O_RDWR|O_CREAT|O_APPEND);    //save ssd info 
    if(save_fd_ < 0){
        log("open Nvme_dump_buffer.txt failed!");
    } */
    while( !thread_interrupt_ ){
        /* DONE 需要根据通道发送对应通道的数据 */
        /* 1、获取记录中断的值，并计算ringbuffer的地址偏移， */
        /* 2、根据偏移发送ddr中数据 */

        if(index_ > 0){
            int chn = index_-1;
            dma_count_[chn] = record_[chn]->GetDmaRecvCount();
            if(dma_count_[chn] == -1){
                log("GetDmaRecvCount error :record_[%d] is stop ",chn);
                sleep(2);
                continue;
            }
            // input_->Enable(0,false);     /* 关所有端口，不需要判断 */
            unsigned long ddr_offset = (dma_count_[chn] - 2)% (ddr_size_/unit_size_);
            temp_head->packed_num = htonl(send_time);
            send_socket_->Send(send_buf,0x1C);
            send_socket_->Send(((const char*)viraddr_base_1_[chn])+ddr_offset*unit_size_,0x200000);
            send_socket_->Send(((const char*)viraddr_base_2_[chn])+ddr_offset*unit_size_,0x200000);
            send_time++;

            /* for(int i=0;i<unit_size_/4096;i++){
                write(save_fd_,((const char*)viraddr_base_1_[chn])+ddr_offset*unit_size_+4096*i,4096);
                write(save_fd_,((const char*)viraddr_base_2_[chn])+ddr_offset*unit_size_+4096*i,4096);
            } */
            if(!(send_time%20))
                log("is send chnl :%d dma_count_[%d]:%d send_time:%d",chn,chn,dma_count_[chn],send_time);
        }
        /* TODO 测试30-40MB/s的速率需要的延时 现在大概需要55ms延时每次发送 */
        this_thread::sleep_for(chrono::milliseconds(100));
    }
    /* close(save_fd_); */
}

} /*namespace mode*/