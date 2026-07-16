#include "h_fpga.h"
#include <chrono>
#include <thread>
#include "x_hardware.h"
#include "logger.h"
#include "common.h"
#include "n_event.h"
namespace hardware {

IMPLEMENT_SINGLETON(FpgaMan)

FpgaMan::FpgaMan(){
    fpga_base_vir_ = FpgaRegMmap();
}
void FpgaMan::SystemReset(){

}
void FpgaMan::PortReset(){
    *(fpga_base_vir_ +0x14) = 1;/*tx_aurora_rst_pb*/
	this_thread::sleep_for(chrono::milliseconds(500));
	*(fpga_base_vir_ +0x14) = 0;
}
void FpgaMan::RecvSendReset(int channel){
    *(fpga_base_vir_ + 0x10/4) = 0;/*gt_rxalign_rstn*/
	*(fpga_base_vir_ + 0x100*(channel+1) + 0) = 1;/*rx_aurora_rst_pb*/
    this_thread::sleep_for(chrono::milliseconds(10));
	*(fpga_base_vir_ + 0x100*(channel+1) + 0) = 0;/*rx_aurora_rst_pb*/
    this_thread::sleep_for(chrono::milliseconds(10));
    *(fpga_base_vir_ + 0x100*(channel+1) + 0) = 1;/*rx_aurora_rst_pb*/
    this_thread::sleep_for(chrono::milliseconds(10));
    *(fpga_base_vir_ + 0x10/4) = 1;/*gt_rxalign_rstn*/
}
void FpgaMan::DmaRest(){}
int FpgaMan::GetVersion(){
    if(fpga_base_vir_ == nullptr){
        log("fpga version read failed: fpga base is null");
        return -1;
    }

    int version = *(fpga_base_vir_ + 0x0); /* CORE_VERSION: 0x82000000 + 16'h0 * 4 */
    log("fpga core version:0x%x", version);
    return version;
}
void FpgaMan::WriteFpga(int offset, int value){
	*(fpga_base_vir_ + offset/4) = value;log("devmem base+%#x 32 0x%x",offset, value);
}
int FpgaMan::ReadFpga(int offset){
    log("devmem base+%#x  0x%x",offset, *(fpga_base_vir_ + offset/4));
    return *(fpga_base_vir_ + offset/4);
}
/*=========================================================================*/
InputInterface::InputInterface(int* addr){
    input_base_ = addr;
}

void InputInterface::Enable(bool onoff){
#if 0
    if(onoff){
		*(input_base_ + 0x12) = 1;/* dma_start */
        sleep(2);
		*(input_base_ + 0x10) = 1;/* rx_en_all */
	} else {
		*(input_base_ + 0x10) = 0;
		*(input_base_ + 0x12) = 0;
	}
#endif
}

void InputInterface::Enable(int channel, bool onoff){
#if 0
    if(onoff)
		*(input_base_ + 0x100 + 4) = 1;/* rx_en */
	else
		*(input_base_ + 0x100 + 4) = 0;
#endif
}

bool InputInterface::IsEnable(int channel){
#if 0
    if(*(input_base_ + 0x100*(channel+1) + 4))
		return true;
	else
		return false;
#endif
    return true;
}

void InputInterface::SoftReset(){
#if 0
    *(input_base_ + 0x3c/4) = 0;/* soft_reset_n */
	this_thread::sleep_for(chrono::milliseconds(100));
	*(input_base_ + 0x3c/4) = 1;
	this_thread::sleep_for(chrono::milliseconds(100));
#endif
}

void InputInterface::SetOtherReg(int channel){
#if 0
    *(input_base_ + 0x40/4) = 0;
    *(input_base_ + 0x48/4) = 0;
    *(input_base_ + 0x4c/4) = 0x400000; /* buf length */
    *(input_base_ + 0x50/4) = 5;        /*  */
    *(input_base_ + 0x54/4) = 1;        /*  */
    *(input_base_ + 0x58/4) = 1;        /*  */
    *(input_base_ + 0x100*(channel+1) + 0) = 64;     /*  */
    *(input_base_ + 0x100*(channel+1) + 1) = 30;     /* 逆程 */
    *(input_base_ + 0x100*(channel+1) + 2) = 5;       /* inner_mode */
    *(input_base_ + 0x100*(channel+1) + 3) = 0;       /* 1: inner_en; 0: outer_en */  
    *(input_base_ + 0x100*(channel+1) + 4) = 1;       /*  */
    *(input_base_ + 0x100*(channel+1) + 5) = 0;       /*  */
    *(input_base_ + 0x100*(channel+1) + 6) = 0;       /*  */
    *(input_base_ + 0x100*(channel+1) + 7) = 1;       /*  */
    *(input_base_ + 0x100*(channel+1) + 8) = 8+channel;/*  */
    *(input_base_ + 0x100*(channel+1) + 9) =    0xffffffff;/*  */
    *(input_base_ + 0x100*(channel+1) + 0xa) =  0xffffffff;  /*  */
    *(input_base_ + 0x100*(channel+1) + 0xb) =  1024;  /*  */
    *(input_base_ + 0x100*(channel+1) + 0xc) =  5;  /*  */
#endif
    printf("[%s-%d] no set channel(%d) reg (NULL reg val) \n", __func__, __LINE__, channel);
}

/*=========================================================================*/
uint64_t FPGA_REG_PHY_ADDR = 0x82000000;
int DMA_MAP_SIZE = 0x100000;
static int * s_fpga_addr = 0;
#define MEM_DEV_NAME  "/dev/mem"
int* FpgaRegMmap(){
    if(s_fpga_addr != NULL)return s_fpga_addr;
    int fd = open(MEM_DEV_NAME,O_RDWR);
    if(fd<0) {
        printf("open %s fail \n", MEM_DEV_NAME);
        return nullptr;
    }
    void *addr = mmap(NULL,DMA_MAP_SIZE,PROT_READ|PROT_WRITE,MAP_SHARED,fd,FPGA_REG_PHY_ADDR);
    if(addr == MAP_FAILED) {
        printf("map %s fail.!!!!!! \n", MEM_DEV_NAME);close(fd);
        return nullptr;
    }
    close(fd);
    printf("dma reg phyaddr %#lx => viraddr %p\n",(FPGA_REG_PHY_ADDR),addr);
    s_fpga_addr = (int*)addr;
    return (int*)addr;
}
int* MapAddrPhy2Vir(unsigned long phy_addr, unsigned long size){
    int fd = open(MEM_DEV_NAME,O_RDWR);
    if(fd<0){
        SendEvent(event::EVENT_ERROR,event::RESERVED_MEM_ERROR,"open /dev/mem fail");
        printf("open %s fail \n", MEM_DEV_NAME);
        return nullptr;
    }
    int * pl_mem_addr = (int*)mmap(NULL,size,PROT_READ|PROT_WRITE,MAP_SHARED,fd,phy_addr);
    if(pl_mem_addr == MAP_FAILED) {
		SendEvent(event::EVENT_ERROR,event::RESERVED_MEM_ERROR,"open /dev/mem fail");
    	printf("map %s fail \n", MEM_DEV_NAME);close(fd);
    	return NULL;
    }
    close(fd);
    printf("mmap phyaddr:%#lx => viraddr:%p\n",phy_addr,pl_mem_addr);
    return pl_mem_addr;
}
int UnMapAddrPhy2Vir(void* phy_addr, unsigned long size){
    printf("unmmap %p\n",phy_addr);
    return munmap(phy_addr, size);
}

} /*namespace hardware*/
