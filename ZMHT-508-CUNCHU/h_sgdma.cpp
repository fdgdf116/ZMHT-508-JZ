#include "h_sgdma.h"
#include "common.h"
#include "logger.h"
#include "n_event.h"
#include <iostream>

const size_t preview_alloc_mem_size = 0x10000000;  

namespace hardware{
using namespace std;

void Sgdma::SetDmaMode(int chn_id, unsigned long dma_addr)
{
	dma_mode_info_t dma_mode;
	dma_mode.type = DMA_MODE_PL | DMA_MODE_COUPLING;
	dma_mode.data = dma_addr;
	unsigned int ret = ioctl(fd_, SET_DMA_MODE, &dma_mode);
	if(ret < 0)  
		printf("dma ioctl fail.!!!!!! \n"); 
	return ;
}

Sgdma::Sgdma(int index, int direction){
    fd_=-1;index_ = index;data_addr_ = nullptr;direction_ = direction;
}
Sgdma::~Sgdma(){
	if (data_addr_) {
		munmap(data_addr_,cma_size_);
	}
	
    if(fd_){close(fd_);fd_ = 0;}
}
int Sgdma::Init(){
    int ret = 0;
	string tmp;
	if(direction_ == MM2S){
		tmp = "/dev/dma_proxy_tx_";
		tmp += to_string(index_);
	} else {
		tmp = "/dev/dma_proxy_rx_";
		tmp += to_string(index_);
	}
	//LOG_WARN("","Create %s", tmp.data());
	fd_ = open(tmp.data(),O_RDWR);
	if(fd_<0) {
    	LOG_FATAL("","open %s fail \n", tmp.data());
    	return -1;
	}
	
	ioctl(fd_, STOP, NULL);
	ioctl(fd_, PORT_RESET, NULL);
	return 0;
}

void Sgdma::DeInit(){
	
}
void Sgdma::StartDma(){

}
void Sgdma::StopDma(){
    interrupt_ = true;
	ioctl(fd_, STOP, NULL);
}
void Sgdma::ResetDma(){
    ioctl(fd_, PORT_RESET, NULL);
}
unsigned int Sgdma::GetSendCount(){
    unsigned int count = ioctl(fd_, GET_SEND_DONE, NULL);
	if(count < 0){
    	LOG_ERROR("","dma ioctl fail ");
	}
	return count;
}
unsigned int Sgdma::GetRecvCount(){
    unsigned int count = ioctl(fd_, GET_RECV_DONE, NULL);
	if(count < 0){
    	LOG_ERROR("","dma ioctl fail ");
	}
	return count;
}
void Sgdma::NewDmaInfo(dma_info_packet* info, int index){

}
int Sgdma::InsertEntry(dma_info_packet* info, int* entry, int length){
    /* int c = info->entry_num;
	if(c >= ENTRY_NUM){
		LOG_ERROR("","dma info struct is full");
		return FAIL;
	}
	info->addr_entry[c] = (long long)(entry); // offset
	info->entry_length[c] = length;
	info->entry_num++; */
	return OK;
}
int Sgdma::SendDmaInfo(dma_info_packet* info){
    if(fd_ < 0){
		LOG_FATAL("","sgdma[%d] not init", index_);
		return FAIL;
	}
	for(int i = 0; i < info->entry_num; i++){
		LOG_DEBUG("","dma info[%d] : 0x%llx 0x%llx",info->index&0xffff,info->addr_entry,info->entry_length);
	}
	//LOG_WARN("","RecordChannel addr:0x%llx, len:0x%llx, entry_num:%d ",info->addr_entry, info->entry_length, info->entry_num);
	int ret = write(fd_, (void*)info, sizeof(dma_info_packet));
	if(ret) {
		LOG_ERROR("","dma SendDmaInfo fail 0x%x", ret);
	}
	return ret;
}
int Sgdma::SelectBlock(){
    fd_set fdset;
	int fd_max = 0;
	struct timeval timeout;
	interrupt_ = false;
	int ret = OK;
	while(!interrupt_){
		FD_ZERO(&fdset);
		FD_SET(fd_, &fdset);
		fd_max = fd_ +1;
	    timeout.tv_sec= 0;
	    timeout.tv_usec = 500000;
		int ret = select(fd_max,&fdset,NULL,NULL,&timeout);
		if(ret == 0) {
			int k = 0;
			if(FD_ISSET(fd_, &fdset)){
				return 1;
			}
			return 0;
		} else if(ret > 0) {
			return 1;
		}
	}
	return 0;
}

void Sgdma::FlushCache(size_t offset){
	ioctl(fd_, FLUSH_CACHE, offset);
}

} /*namespace hardware*/