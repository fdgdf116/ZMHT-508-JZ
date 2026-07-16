/*
 * NvmeReadFifo.cpp
 *
 *  Created on: 2020年11月14日
 *      Author: Administrator
 */
//#define DEBUG
#include "logger.h"
#include "NvmeCmdQueue.h"


namespace hardware {
using namespace std;

#define XPAR_XDMA_0_BASEADDR  0x0

#define MAX_SNAP_DRIVES       1
#define DRIVE0_AQ_PTR_START   0x0000 /* 0x0000 -> 0x0040 -> 0x0080 -> 0x00c0 */
#define DRIVE1_AQ_PTR_START   0x3780 /* 0x3780 -> 0x37c0 -> 0x3800 -> 0x3840 */
#define ADMIN_Q_ENTRIES       4

/* NVMe Admin Register */
#define ADMIN_CONTROL_REG     0x80    /* Admin Control Register */
#define ADMIN_CONTROL_ENA     0x01    /* Enable NVMe Host */
#define ADMIN_CONTROL_EAINC   0x02    /* Enable Auto-increment Addressing */
#define ADMIN_CONTROL_CES     0x04    /* Clear Error Status */

#define ADMIN_STATUS_REG      0x84    /* Admin Status Register */
#define ADMIN_STATUS_REDAY    0x01    /* NVMe Host Ready */
#define ADMIN_STATUS_ERROR    0x02    /* Error Error Condition Detected */
#define ADMIN_STATUS_SSD0     0x04    /* Admin Command to SSD0 Complete */
#define ADMIN_STATUS_SSD1     0x08    /* Admin Command to SSD1 Complete */

#define ADMIN_BUFFER_ADDR_REG 0x88    /* Buffer Address for accessing buffer data */
#define ADMIN_PCIE_ADDR_REG   0x8c    /* PCIe address for accessing PCIe space */
#define ADMIN_NSID_REG        0x90    /* NVMe Namespace ID */
#define ADMIN_ASQ_INDEX_REG   0x94    /* Admin Sub. queue Indexes */
#define ADMIN_ASQ_INDEX_SSD0  0xFF    /* Bits 0 : 7 SSD0 Index (we use 0:2) */
#define ADMIN_ASQ_INDEX_SSD1  0xFF0000 /* Bits 23:16 SSD1 Index (we use 18:16 */
#define ADMIN_SCRATCH_REG     0x98    /* Scratch Reg */

#define DEFAULT_WAIT_US       1000     /* usec to wait */

#define PROGRESS_ssd_0_initdone  0x01
#define PROGRESS_ssd_0_IOQueueUp 0x02
#define PROGRESS_ssd_1_initdone  0x04
#define PROGRESS_ssd_1_IOQueueUp 0x08

NvmeCmdQueue::NvmeCmdQueue(int index, int* xdma_addr, int* nvme_addr){
	// TODO Auto-generated constructor stub
	nvme_addr_ = nvme_addr;
	xdma_addr_ = xdma_addr;
	index_ = index;

	for(int i=0 ; i < MAX_CHANNEL_NUM; i++){
		write_count_[i] = 0;
		write_done_count_[i] = 0;
		read_count_[i] = 0;
		read_done_count_[i] = 0;
	}
	LOG_DEBUG("","[%d] nvme 0x%llx xdma 0x%llx ", index, nvme_addr_ , xdma_addr_);
}

NvmeCmdQueue::~NvmeCmdQueue() {
	// TODO Auto-generated destructor stub
}


int NvmeCmdQueue::Init(int set_mps)
{
	int rc = OK;
	int ch;
	void *handle = NULL;
	int card = 0;        /* Default, Card 0 */
	int drive = 0;
	char buf[100] = {0};
	unsigned long have_nvme = 0;
	unsigned int drive_mask = 0x03;       /* Enable drive 0 and 1 bits in mask */
	unsigned int new_drive_mask = 0x00;

	save_fd_ = open("./Nvme_dump_buffer.txt",O_RDWR|O_CREAT|O_APPEND);    //save ssd info 
	if(save_fd_ < 0){
		log("open Nvme_dump_buffer.txt failed!");
	}
	if (index_ == 0) {
	    ftruncate(save_fd_,0);
	    lseek(save_fd_,0,SEEK_SET);
	}
	sprintf(buf,"SSD%d:\n",index_);
	write(save_fd_,buf,strlen(buf));

	/* set Namespace Identifier to 1 */
	NvmeHostWrite(ADMIN_NSID_REG, 1);
	/* enable NVMe host */
	NvmeHostWrite(ADMIN_CONTROL_REG, ADMIN_CONTROL_ENA);

	/* Get Prog Reg */
	g_prog_reg_ = NvmeHostRead(ADMIN_SCRATCH_REG);

	for (drive = 0; drive < MAX_SNAP_DRIVES; drive++) {
		/* Check which drive to init */
		if (0 == (drive_mask & (1 << drive)))
			continue;
		save_log("Init SSD[%d] set_mps:%d", drive, set_mps);
		for (int i = 0; i < MAX_SNAP_DRIVES; i++){
			LOG_DEBUG("","SSD[%d] InitDone: %d QueueDone: %d",i, ssdinitdone(i), ssdIOQueueUp(i));
		}

		rc = WaitLinkUp( drive);
		if (0 == rc) {
			/* Init NVME PCIe */
			if (false == ssdinitdone(drive)) {
				pcie_setup( drive);
				rc = nvme_init(drive,set_mps);
				if (0 == rc)
					set_ssdinitdone(drive);
			}
			if (ssdinitdone(drive))
				rc = nvme_init2( drive);
		}
	}

	/* Save Prog Reg */
	NvmeHostWrite(ADMIN_SCRATCH_REG, (int)g_prog_reg_);

//	lba_num = 8192 / 2  -1;
//	lba_l = 0;
//	lba_h = 0;
//	prp_addr_l = 0x80000000;
//	prp_addr_h = 0;
//	NvmeHostWrite( 0x0, prp_addr_l);
//	NvmeHostWrite( 0x4, prp_addr_h);
//	NvmeHostWrite( 0x8, lba_l);
//	NvmeHostWrite( 0xc, lba_h);
//	NvmeHostWrite( 0x10, lba_num);
//	cmd = 0x10 + (0 * 0x20);
//	NvmeHostWrite( 0x14, cmd);
//	while((NvmeHostRead( 4) & 0x03) != 0x01)
//	{
//		LOG_WARN("","TRACK_0: %x", NvmeHostRead(4));
//	}

	write(save_fd_,"\n",1);
	close(save_fd_);

	return OK;
}

int NvmeCmdQueue::N_Write2MB(NVME_SIZE start_sector, int* src_ddr_addr, int channel){
	/* int opcode = 1 << 16; */
	int opcode = 1;
	if(channel >= MAX_CHANNEL_NUM)
		return -1;

	//LOG_WARN("","start_sector %lld  phy addr 0x%llx channel %d opcode 0x%x",start_sector, src_ddr_addr,channel,opcode);
	/* 由于威固盘每次最大搬运128k(512b * 256)，搬运8次为1MB，搬运16次为2MB */
	for (int i = 0;i < 16;i++)
	{
		uint32_t lba_h = ((start_sector + 256 * i)>>32)&0xffffffff;
		uint32_t lba_l = ((start_sector + 256 * i))&0xffffffff;
		uint32_t ddr_h = 1;
		uint32_t ddr_l = ((NVME_SIZE)(src_ddr_addr + i * 0x20000 / 4))&0xffffffff;

    	Operation(opcode, channel,
    		NEW_SSD_MAX_TRANS_SECTOR-1,    // NEW_SSD_MAX_TRANS_SECTOR - 1: 255
                   lba_h  ,
                   lba_l  ,
                   ddr_h  ,
                   ddr_l  );
	}
//    while((NvmeHostRead(0x4) & 0x03) != 0x01);
    /* write_count_[channel]++; */		/* 是否需要移至在上for循环中？ */
	return 0;
}

int NvmeCmdQueue::N_Write1MB(NVME_SIZE start_sector, int* src_ddr_addr, int channel){
	/* int opcode = 1 << 16; */
	int opcode = 1;
	if(channel >= MAX_CHANNEL_NUM)
		return -1;

	//LOG_WARN("","start_sector %lld  phy addr 0x%llx channel %d opcode 0x%x",start_sector, src_ddr_addr,channel,opcode);
	/* 由于威固盘每次最大搬运128k(512b * 256)，搬运8次为1MB，搬运16次为2MB */
	for (int i = 0;i < 8;i++)
	{
		uint32_t lba_h = ((start_sector + 256 * i)>>32)&0xffffffff;
		uint32_t lba_l = ((start_sector + 256 * i))&0xffffffff;
		uint32_t ddr_h = 1;
		uint32_t ddr_l = ((NVME_SIZE)(src_ddr_addr + i * 0x20000 / 4))&0xffffffff;

    	Operation(opcode, channel,
    		NEW_SSD_MAX_TRANS_SECTOR-1,    // NEW_SSD_MAX_TRANS_SECTOR - 1: 255
                   lba_h  ,
                   lba_l  ,
                   ddr_h  ,
                   ddr_l  );
	}
//    while((NvmeHostRead(0x4) & 0x03) != 0x01);
    /* write_count_[channel]++; */		/* 是否需要移至在上for循环中？ */
	return 0;
}


//实际项目中只会用到以2MByte为单位的传输， 隐藏了更多内部细节，取代老的Write接口  muxiaowei 20210125
int NvmeCmdQueue::Write2MB(int beginMB, int* src_ddr_addr, int channel){

	if(channel >= MAX_CHANNEL_NUM)
		return -1;

	NVME_SIZE start_sector = NVME_SIZE(beginMB)/ONCE_TRANS_MB*MAX_TRANS_SECTOR;
	LOG_DEBUG("","start_sector %lld  phy addr 0x%llx ",start_sector, src_ddr_addr);
	uint32_t lba_h = (start_sector>>32)&0xffffffff;
	uint32_t lba_l = (start_sector)&0xffffffff;
	uint32_t ddr_h = ((NVME_SIZE)src_ddr_addr>>32)&0xffffffff;
	uint32_t ddr_l = ((NVME_SIZE)src_ddr_addr)&0xffffffff;

    Operation(1, channel,
    		MAX_TRANS_SECTOR-1,    //max:4095
                   lba_h  ,
                   lba_l  ,
                   ddr_h  ,
                   ddr_l  );

//    while((NvmeHostRead(0x4) & 0x03) != 0x01);
    /* write_count_[channel]++; */
	return 0;
}

int NvmeCmdQueue::Write(NVME_SIZE start_sector, int sector_num, int* src_ddr_addr, int channel)
{
	if((sector_num > MAX_TRANS_SECTOR)||(sector_num < 1)){
		LOG_ERROR("","sector %d > MAX_TRANS_SECTOR  or < 1", sector_num);
		return FAIL;
	}

	if(channel >= MAX_CHANNEL_NUM)
		return -1;
	//log("start_sector %lld  phy addr %p ",start_sector, src_ddr_addr);
	uint32_t lba_h = (start_sector>>32)&0xffffffff;
	uint32_t lba_l = (start_sector)&0xffffffff;
	/* uint32_t ddr_h = ((NVME_SIZE)src_ddr_addr>>32)&0xffffffff; */
	uint32_t ddr_h = 1;
	uint32_t ddr_l = ((NVME_SIZE)src_ddr_addr)&0xffffffff;

    Operation(1, channel,
    		//MAX_TRANS_SECTOR-1,    //max:4095
				sector_num-1,
                   lba_h  ,
                   lba_l  ,
                   ddr_h  ,
                   ddr_l  );

//    while((NvmeHostRead(0x4) & 0x03) != 0x01);
    /* write_count_[channel]++; */
	return OK;
}

int NvmeCmdQueue::get_Write_count_num(int channel)
{
	return write_count_[channel];
}

int NvmeCmdQueue::Get_SSD_size_T()
{
	return SSD_Size_;
}

int NvmeCmdQueue::Get_SSD_vid()
{
	return SSD_vid_;
}

int NvmeCmdQueue::N_Read2MB(NVME_SIZE start_sector, int* dest_ddr_addr, int channel)
{
	/* int opcode = 2 << 16; */
	/* int opcode = 0; */
	int opcode = 2;
	if(channel >= MAX_CHANNEL_NUM)
		return -1;

	LOG_DEBUG("","start_sector %lld  phy addr 0x%llx ",start_sector, dest_ddr_addr);

	/* 由于威固盘每次最大搬运128k(512b * 256)，搬运8次为1MB，搬运16次为2MB */
	for (int i = 0;i < 16;i++)
	{
		uint32_t lba_h = ((start_sector + 256 * i)>>32)&0xffffffff;
		uint32_t lba_l = ((start_sector + 256 * i))&0xffffffff;
		uint32_t ddr_h = 1;
		uint32_t ddr_l = ((NVME_SIZE)(dest_ddr_addr + i * 0x20000 / 4))&0xffffffff;

    	Operation(opcode, channel,
    		NEW_SSD_MAX_TRANS_SECTOR-1,    // NEW_SSD_MAX_TRANS_SECTOR - 1: 255
                   lba_h  ,
                   lba_l  ,
                   ddr_h  ,
                   ddr_l  );
	}

//    while((NvmeHostRead(0x4) & 0x03) != 0x01);
    /* read_count_[channel]++; */
	return OK;
}

int NvmeCmdQueue::N_Read1MB(NVME_SIZE start_sector, int* dest_ddr_addr, int channel)
{
	/* int opcode = 2 << 16; */
	/* int opcode = 0; */
	int opcode = 2;
	if(channel >= MAX_CHANNEL_NUM)
		return -1;

	LOG_DEBUG("","start_sector %lld  phy addr 0x%llx ",start_sector, dest_ddr_addr);

	/* 由于威固盘每次最大搬运128k(512b * 256)，搬运8次为1MB，搬运16次为2MB */
	for (int i = 0;i < 8;i++)
	{
		uint32_t lba_h = ((start_sector + 256 * i)>>32)&0xffffffff;
		uint32_t lba_l = ((start_sector + 256 * i))&0xffffffff;
		uint32_t ddr_h = 1;
		uint32_t ddr_l = ((NVME_SIZE)(dest_ddr_addr + i * 0x20000 / 4))&0xffffffff;

    	Operation(opcode, channel,
    		NEW_SSD_MAX_TRANS_SECTOR-1,    // NEW_SSD_MAX_TRANS_SECTOR - 1: 255
                   lba_h  ,
                   lba_l  ,
                   ddr_h  ,
                   ddr_l  );
	}

//    while((NvmeHostRead(0x4) & 0x03) != 0x01);
    /* read_count_[channel]++; */
	return OK;
}


//实际项目中只会用到以2MByte为单位的传输， 隐藏了更多内部细节，取代老的Write接口  muxiaowei 20210125
int NvmeCmdQueue::Read2MB(int beginMB, int* dest_ddr_addr, int channel)
{

	if(channel >= MAX_CHANNEL_NUM)
		return -1;

	NVME_SIZE start_sector = NVME_SIZE(beginMB)/ONCE_TRANS_MB*MAX_TRANS_SECTOR;
	LOG_DEBUG("","start_sector %lld  phy addr 0x%llx ",start_sector, dest_ddr_addr);

	uint32_t lba_h = (start_sector>>32)&0xffffffff;
	uint32_t lba_l = (start_sector)&0xffffffff;
	uint32_t ddr_h = ((NVME_SIZE)dest_ddr_addr>>32)&0xffffffff;
	uint32_t ddr_l = ((NVME_SIZE)dest_ddr_addr)&0xffffffff;


    Operation(0, channel,
    		MAX_TRANS_SECTOR -1,    //max:4095
                   lba_h  ,
                   lba_l  ,
                   ddr_h  ,
                   ddr_l  );

//    while((NvmeHostRead(0x4) & 0x03) != 0x01);
    /* read_count_[channel]++; */
	return OK;
}

int NvmeCmdQueue::Read(NVME_SIZE start_sector, int sector_num, int* dest_ddr_addr, int channel)
{
	int opcode = 2;
	LOG_DEBUG("","start_sector %lld sector_num %d  dest_ddr_addr %llx",start_sector, sector_num, dest_ddr_addr);

	if(channel >= MAX_CHANNEL_NUM)
		return -1;

	uint32_t lba_h = (start_sector>>32)&0xffffffff;
	uint32_t lba_l = (start_sector)&0xffffffff;
	/* uint32_t ddr_h = ((NVME_SIZE)dest_ddr_addr>>32)&0xffffffff; */
	uint32_t ddr_h = 1;
	uint32_t ddr_l = ((NVME_SIZE)dest_ddr_addr)&0xffffffff;
    Operation(opcode, channel,
    		/* MAX_TRANS_SECTOR -1, */    //max:4095
				sector_num - 1,
                   lba_h  ,
                   lba_l  ,
                   ddr_h  ,
                   ddr_l  );

//    while((NvmeHostRead(0x4) & 0x03) != 0x01);
    /* read_count_[channel]++; */
	return OK;
}

//从完成标记队列中数完成事件的个数
NVME_SIZE NvmeCmdQueue::WriteDoneCount(int channel)
{
	if(channel >= MAX_CHANNEL_NUM)
		return -1;

	lock_guard<mutex> lock(mutex_);

	while((NvmeHostRead(channel*8 + 8) & 0x03) == 0x01)  //  write opcode = 1,   action id N=1 ,   reg offset = 8
	{
		write_done_count_[channel]++;
		LOG_DEBUG("","WriteDone %d", write_done_count_[channel]);
	}
	return write_done_count_[channel];
}

NVME_SIZE NvmeCmdQueue::ReadDoneCount(int channel)
{
	if(channel >= MAX_CHANNEL_NUM)
		return -1;

	lock_guard<mutex> lock(mutex_);

	while((NvmeHostRead(channel*8+4) & 0x03) == 0x01)//  read opcode = 0,   action id N=0,  reg offset = 4
	{
		read_done_count_[channel]++;
		LOG_DEBUG("","ReadDone %d", read_done_count_[channel]);
	}
	return read_done_count_[channel];
}

int NvmeCmdQueue::Get_SQ_Waiting(){
	return (NvmeHostRead(0x44)>>8)&0xFF;
}
int NvmeCmdQueue::Get_SQ_Speace(){
	return (NvmeHostRead(0x48)>>8)&0xFF;
}

//fpga 那边没有提供状态机复位的机制，如果复位只能重新初始化
int NvmeCmdQueue::Reset(int channel)
{
	lock_guard<mutex> lock(mutex_);
	while((NvmeHostRead(channel*8+4) & 0x03) == 0x01){}//  read opcode = 0,   action id N=0,  reg offset = 4
	while((NvmeHostRead(channel*8+8) & 0x03) == 0x01){}  //  write opcode = 1,   action id N=1 ,   reg offset = 8
	write_done_count_[channel] = 0;
	read_done_count_[channel] = 0;

	return OK;
}

int NvmeCmdQueue::WriteCountReset(int channel)
{
	write_count_[channel] = 0;
	read_count_[channel] = 0;
	/* write_done_count_[channel] = 0; */
	return OK;
}

int NvmeCmdQueue::ReadCountReset(int channel)
{
	write_count_[channel] = 0;
	read_count_[channel] = 0;
	/* read_done_count_[channel] = 0; */
	return OK;
}
int NvmeCmdQueue::nvme_init(int drive,int set_mps)
{
	uint64_t drive_offset;
	uint32_t data, queue_entries, mps;
	int rc;

	if (1 == drive)
		drive_offset = 0x10000000;
	else drive_offset = 0;
	data = drive_read(drive, 0x0000);
	LOG_DEBUG("","           Cap Register(0): 0x%8.8x", data);
	data = drive_read(drive, 0x0004);
	mps = (data >> 20) & 0xf;
	LOG_DEBUG("","           Cap Register(4): 0x%8.8x Max Page Size: 0x%x",
		data, mps);
	//data = (4 << 20) | (6 << 16) | (mps << 7);
	/* mps    128K 7         2MB 15 */
	data = (4 << 20) | (6 << 16) | (set_mps << 7);
	drive_write(drive, 0x14, data);
	log("data: 0x%x",data);

	queue_entries = (((ADMIN_Q_ENTRIES - 1) << 16) | (ADMIN_Q_ENTRIES - 1));
	drive_write(drive, 0x24, queue_entries);
	drive_write(drive, 0x30, 0x30000000 + drive_offset);
	drive_write(drive, 0x34, 0x0000);
	drive_write(drive, 0x28, 0x8000000 + drive_offset);
	drive_write(drive, 0x2c, 0x0000);
	drive_write(drive, 0x14, data | 1); /* disable auto increment of NVMe host */
	rc = drive_wait_for_ready(drive);
	//LOG_WARN("","[%s] Exit SSD[%d] rc: %d", __func__, drive, rc);
	save_log("[%s] Exit SSD[%d] rc: %d\n", __func__, drive, rc);
	return rc;
}

int NvmeCmdQueue::nvme_init2(int drive)
{
	int rc = 0;
	uint32_t data;

	LOG_DEBUG("","[%s] Enter SSD[%d]", __func__, drive);
	data = drive_read(drive, 0x003c);
	//LOG_WARN("","SSD[%d] Capability Register: 0x%x", drive, data);
	save_log("SSD[%d] Capability Register: 0x%x\n", drive, data);
	rc = drive_get_features(drive);
	if (0 == rc)
		rc = drive_set_features(drive);
	if (0 == rc)
		rc = drive_send_identify(drive);
//	drive_dump_buffer(64);
	save_drive_dump_buffer(24);
	if (0 == rc)
		rc = drive_send_identify2(drive);
//	drive_dump_buffer(64);
	if (0 == rc) {
		if (!ssdIOQueueUp(drive)) {
			rc = create_io_queues(drive);
			if (0 == rc) {
				set_ssdIOQueueUp(drive);
				drive_get_features(drive);
			}
		}
	}
	//LOG_WARN("","[%s] SSD[%d] Exit rc: %d", __func__, drive, rc);
	save_log("[%s] SSD[%d] Exit rc: %d\n", __func__, drive, rc);
	return rc;
}

#if 0
int NvmeCmdQueue::WaitLinkUp(int drive)
{
	int rc = 1;
	uint32_t data;
	uint64_t addr, offset;
	int width, i, ltssm_state;

	offset = 0;    /* for drive 0 */
	if (0 == drive)
	    offset = XPAR_XDMA_0_BASEADDR;  /* Offset for SSD 0 */
	addr = 0x00000144 + offset;
	data = XdmaCtrlRead(addr);
	/* Decode Status */
	LOG_WARN("","SSD[%d] PCIE ", drive);
	/* Wait Until PCIE Link is up */
	for (i = 0; i < 3; i++) {
		data = XdmaCtrlRead(addr);
		/* Decode PCIE State Machine state */
		ltssm_state = (data & 0x1f8) >> 3;
		LOG_WARN("","SSD[%d] (%2.2d) PCIE State: %2.2d",
			drive, i, ltssm_state);
		if (0x800 & data) {    /* Check for Link Up */
			LOG_WARN(""," -> UP (after %d sec).", i*2);
			rc = 0;
			break;
		}
		sleep(1);
	}
	LOG_WARN("","SSD[%d] PCIE Link Rate: ", drive);
	if(0x1000 & data){
		LOG_WARN("","Gen3");
	}
	else {
			if(0x1 & data){
				LOG_WARN("","Gen2 @ 5 GT/s");
			}
			else{
				LOG_WARN("","Gen2 @ 2.5 GT/s");
			}
	}
	width = (data & 0x6) >> 1;
	switch (width) {
		case 0: LOG_WARN("","Link With:1"); break;
		case 1: LOG_WARN("","Link With:2"); break;
		case 2: LOG_WARN("","Link With:4"); break;
		case 3: LOG_WARN("","Link With:8"); break;
	}
	if (0 != rc)
		LOG_ERROR("","Error: PCIE Link Reports: 0x%8.8x", data);
	return rc;
}
#else
int NvmeCmdQueue::WaitLinkUp(int drive)
{
	int rc = 1;
	uint32_t data;
	uint64_t addr, offset;
	int width, i, ltssm_state;

	offset = 0;    /* for drive 0 */
	if (0 == drive)
	    offset = XPAR_XDMA_0_BASEADDR;  /* Offset for SSD 0 */
	addr = 0x00000144 + offset;
	data = XdmaCtrlRead(addr);
	/* Decode Status */
	save_log("SSD[%d] PCIE \n", drive);
	/* Wait Until PCIE Link is up */
	for (i = 0; i < 3; i++) {
		data = XdmaCtrlRead(addr);
		/* Decode PCIE State Machine state */
		ltssm_state = (data & 0x1f8) >> 3;
		save_log("SSD[%d] (%2.2d) PCIE State: %2.2d \n",
			drive, i, ltssm_state);
		if (0x800 & data) {    /* Check for Link Up */
			save_log(" -> UP (after %d sec).\n", i*2);
			rc = 0;
			break;
		}
		sleep(1);
	}
	save_log("SSD[%d] PCIE Link Rate: \n", drive);
	if(0x1000 & data){
		save_log("Gen3 \n");
	}
	else {
			if(0x1 & data){
				save_log("Gen2 @ 5 GT/s \n");
			}
			else{
				save_log("Gen2 @ 2.5 GT/s \n");
			}
	}
	width = (data & 0x6) >> 1;
	switch (width) {
		case 0: save_log("Link With:1\n"); break;
		case 1: save_log("Link With:2\n"); break;
		case 2: save_log("Link With:4\n"); break;
		case 3: save_log("Link With:8\n"); break;
	}
	if (0 != rc)
		LOG_ERROR("","Error: PCIE Link Reports: 0x%8.8x", data);
	return rc;
}
#endif

bool NvmeCmdQueue::ssdinitdone(int drive)
{
	uint64_t prog_reg;
	uint64_t mask;

	g_prog_reg_ = g_prog_reg_;
	if (0 == drive)
		mask = PROGRESS_ssd_0_initdone;
	else    mask = PROGRESS_ssd_1_initdone;
	if (g_prog_reg_ & mask)
		return true;
	return false;
}

void NvmeCmdQueue::set_ssdinitdone(int drive)
{
	if (0 == drive)
		g_prog_reg_ |= PROGRESS_ssd_0_initdone;
	else
		g_prog_reg_ |= PROGRESS_ssd_1_initdone;
}



bool NvmeCmdQueue::ssdIOQueueUp(int drive)
{
	uint64_t mask;

	if (0 == drive)
		mask = PROGRESS_ssd_0_IOQueueUp;
	else    mask = PROGRESS_ssd_1_IOQueueUp;
	if (g_prog_reg_ & mask)
		return true;
	return false;
}

void NvmeCmdQueue::set_ssdIOQueueUp(int drive)
{
	if (0 == drive)
		g_prog_reg_ |= PROGRESS_ssd_0_IOQueueUp;
	else
		g_prog_reg_ |= PROGRESS_ssd_1_IOQueueUp;

}


/*
 * Class: NVME_Drive
 */

void NvmeCmdQueue::drive_write(int drive, uint32_t addr, uint32_t data)
{
	if (1 == drive)
		addr += 0x2000;
	NvmeHostWrite(0x0008c, addr);
	NvmeHostWrite(0x00104, data);
}

uint32_t NvmeCmdQueue::drive_read(int drive, uint32_t addr)
{
	uint32_t data;

	if (1 == drive)
		addr += 0x2000;
	NvmeHostWrite(0x0008c, addr);
	data = NvmeHostRead(0x00104);
	return data;
}


int NvmeCmdQueue::drive_wait_for_ready(int drive)
{
	int i;
	uint32_t data;
	int rc = 1;

	//LOG_WARN("","[%s] Enter SSD[%d]", __func__, drive);
	save_log("[%s] Enter SSD[%d]\n", __func__, drive);
	for (i = 0; i < 100; i++) {
		data = drive_read(drive, 0x0000001c);
		if (data) {
			rc = 0;
			break;
		}
		usleep(DEFAULT_WAIT_US);
	}
	if (0 != rc)
		LOG_DEBUG("","     Error SSD[%d] Not Ready after %d Retries. 0x%x",
			drive, i, data);
	LOG_DEBUG("","[%s] Exit SSD[%d] after: %d data: 0x%x rc: %d",
		__func__, drive, i, data, rc);
	return rc;
}

int NvmeCmdQueue::drive_wait_for_complete(int drive)
{
	int i;
	uint32_t data, mask;
	int rc = 1;

	LOG_DEBUG("","[%s] Enter SSD[%d]", __func__, drive);
	NvmeHostWrite(ADMIN_CONTROL_REG,
		(ADMIN_CONTROL_ENA | ADMIN_CONTROL_CES));    /* Clear Error Bit */
	if (0 == drive)
		mask = ADMIN_STATUS_SSD0;
	else    mask = ADMIN_STATUS_SSD1;

	for (i = 0; i < 100; i++) {
		data = NvmeHostRead(ADMIN_STATUS_REG);
		if (data & ADMIN_STATUS_ERROR) {
			LOG_DEBUG("","   Error: SSD[%d] waiting for Admin Command to complete: 0x%x",
				drive, data);
			break;
		}
		if (data & mask) {
			rc = 0;     /* OK */
			break;
		}
		usleep(DEFAULT_WAIT_US);
	}
	if (0 != rc)
		LOG_ERROR(""," Error: SSD[%d] Not Ready after %d Retries. Status Reg: 0x%x",drive, i, data);

	LOG_DEBUG("","[%s] Exit SSD[%d] Data: 0x%x rc: %d",	__func__, drive, data, rc);
	return rc;
}

uint32_t NvmeCmdQueue::drive_get_aq_ptr(int drive)
{
	uint32_t index;
	uint32_t aq_ptr = DRIVE0_AQ_PTR_START;

	index = NvmeHostRead(ADMIN_ASQ_INDEX_REG);
	if (1 == drive) {
		index = index >> 16;
		aq_ptr =  DRIVE1_AQ_PTR_START;
	}
	aq_ptr += (index & 0x3) * 0x40;
	LOG_DEBUG("","[%s] SSD[%d] Index: %d AQ_Ptr: 0x%4.4x",
		__func__, drive, index, aq_ptr);
	return aq_ptr;
}

int NvmeCmdQueue::drive_exec(int drive, uint32_t *data)
{
	int rc;
	uint32_t cmd, offset;

	LOG_DEBUG("","Enter SSD[%d]",  drive);
	offset = drive_get_aq_ptr(drive);
	NvmeHostWrite(ADMIN_BUFFER_ADDR_REG, offset);
	nvme_fill_buffer(data, 16);
	cmd = 0x2 + (drive * 0x20);
	NvmeHostWrite(0x14, cmd);
	rc = drive_wait_for_complete(drive);
	LOG_DEBUG("","Exit SSD[%d] rc: %d", drive, rc);
	return rc;
}

uint32_t create_io_q1_data[2][16] = {
	{0x00005,0,0,0,0,0,0x38000000,0,0,0,0xd90001,1,0,0,0,0},
	{0x20005,0,0,0,0,0,0x48000000,0,0,0,0xd90001,1,0,0,0,0},
};
uint32_t create_io_q2_data[2][16] = {
	{0x00001,0,0,0,0,0,0x10000000,0,0,0,0xd90001,0x10005,0,0,0,0},
	{0x20001,0,0,0,0,0,0x20000000,0,0,0,0xd90001,0x10005,0,0,0,0},
};
int NvmeCmdQueue::create_io_queues(int drive)
{
	int rc = 0;

	LOG_DEBUG("","Enter SSD[%d]", drive);
	rc = drive_exec(drive,  &create_io_q1_data[drive][0]);
	if (0 == rc)
		rc = drive_exec(drive,  &create_io_q2_data[drive][0]);
	LOG_DEBUG("","Exit rc: %d", rc);
	return rc;
}

#if 1
uint32_t send_identify_data[2][16] = {
	{0x00006,0,0,0,0,0,0x50000000,0,0,0,1,0,0,0,0,0},
	{0x20006,0,0,0,0,0,0x50000000,0,0,0,1,0,0,0,0,0},
};
int NvmeCmdQueue::drive_send_identify(int drive)
{
	int rc;

	LOG_DEBUG("","Enter SSD%d", drive);
	rc = drive_exec(drive, &send_identify_data[drive][0]);
	LOG_DEBUG("","Exit rc: %d", rc);
	return rc;
}
#endif

uint32_t send_identify_data2[2][16] = {
	{0x00006,1,0,0,0,0,0x50000000,0,0,0,0,0,0,0,0,0},
	{0x20006,1,0,0,0,0,0x50000000,0,0,0,0,0,0,0,0,0},
};
int NvmeCmdQueue::drive_send_identify2(int drive)
{
	int rc;

	LOG_DEBUG("","Enter SSD[%d]",  drive);
	rc = drive_exec(drive, &send_identify_data2[drive][0]);
	LOG_DEBUG("","Exit rc: %d",  rc);
	return rc;
}

uint32_t set_features_data[2][16] = {
	{0x00009,0,0,0,0,0,0,0,0,0,1,0,0,0,0,0},
	{0x20009,0,0,0,0,0,0,0,0,0,1,0,0,0,0,0},
};

int NvmeCmdQueue::drive_set_features(int drive)
{
	int rc;

	LOG_DEBUG("","[%s] Enter SSD[%d]", __func__, drive);
	rc = drive_exec(drive, &set_features_data[drive][0]);
	LOG_DEBUG("","[%s] Exit rc: %d", __func__, rc);
	return rc;
}

uint32_t get_features_data[2][16] = {
	{0x0000a,0,0,0,0,0,0,0,0,0,7,0,0,0,0,0},
	{0x2000a,0,0,0,0,0,0,0,0,0,7,0,0,0,0,0},
};
int NvmeCmdQueue::drive_get_features(int drive)
{
	int rc;

	LOG_DEBUG("","[%s] Enter SSD[%d]", __func__, drive);
	rc = drive_exec(drive, &get_features_data[drive][0]);
	LOG_DEBUG("","[%s] Exit rc: %d", __func__, rc);
	return rc;
}


void NvmeCmdQueue::nvme_fill_buffer(uint32_t *buffer, int size)
{
	int i;
	LOG_DEBUG("","[%s] Enter from Data @: %p Size: %d Bytes", __func__, buffer, size);
	/* Set Auto increment, Enable NVME Host, Clear Error status */
	NvmeHostWrite(ADMIN_CONTROL_REG,
		(ADMIN_CONTROL_ENA | ADMIN_CONTROL_CES | ADMIN_CONTROL_EAINC));
	for (i = 0 ; i < size; i++)
		NvmeHostWrite(0x100, *buffer++);
	LOG_DEBUG("","[%s] Exit");
}

#if 1
void NvmeCmdQueue::drive_dump_buffer(int n)
{
	uint32_t data;
	uint64_t addr;
	uint32_t dump_num = n - 1;;
	addr = 0;
	//nvme_write(ADMIN_BUFFER_ADDR_REG, 0x6f0);
	//nvme_write(ADMIN_BUFFER_ADDR_REG, 0x1bc0b + addr);
	while (n--) {
		NvmeHostWrite(ADMIN_BUFFER_ADDR_REG, 0x1bc0 + addr);
		addr = addr + 4;
		data = NvmeHostRead(0x100);
		LOG_WARN("","Buffer data word %d : 0x%x", dump_num - n, data);
	}
}

void NvmeCmdQueue::save_log(const char *format, ...)
{
	int ret;
	char save_buffer[100] = {0};

	sprintf(save_buffer,format);
	ret = write(save_fd_,save_buffer,strlen(save_buffer));
	if(ret < 0){
		log("write Nvme_dump_buffer.txt failed!");
	}
}

void NvmeCmdQueue::save_drive_dump_buffer(int n)
{
	uint32_t data;
	uint64_t addr = 0;
	uint32_t dump_num = n - 1;
	int ret;
	char save_buffer[100] = {0};

	//nvme_write(ADMIN_BUFFER_ADDR_REG, 0x6f0);
	//nvme_write(ADMIN_BUFFER_ADDR_REG, 0x1bc0b + addr);
	while (n--) {
		NvmeHostWrite(ADMIN_BUFFER_ADDR_REG, 0x1bc0 + addr);
		addr = addr + 4;
		data = NvmeHostRead(0x100);
		//LOG_WARN("","Buffer data word %d : 0x%x", dump_num - n, data);
		memset(save_buffer,0,sizeof(save_buffer));
		/*if(dump_num - n == 1)
		{
			int value = data & ~(0xff<<24);
			sprintf(save_buffer,"Buffer data word %d : 0x%x        SSD TYPE:%s\n",
							 dump_num - n, data,(char *)&value);
		}else*/
			sprintf(save_buffer,"Buffer data word %d : %s \n", dump_num - n, &data);
			if((dump_num - n) == 0){
				log("data:0x%x",data);
				SSD_vid_ = ((data>>16)&0xFFFF);
				log("SSD_vid_:0x%x",SSD_vid_);
			}
			if((dump_num - n) == 1){
				log("data:0x%x",data);
				if(SSD_vid_ == 0x1987){
					SSD_Size_ = ((data)&0xFF) - 0x30;
				}else{
					SSD_Size_ = ((data>>16)&0xFF) - 0x30;
				}
				log("SSD_Size_:%d",SSD_Size_);
			}
		ret = write(save_fd_,save_buffer,strlen(save_buffer));
		if(ret < 0){
			log("write Nvme_dump_buffer.txt failed!");
			break;
		}
	}

}
#endif


/*
 *  End of Class NVME_Drive
 */
struct pcie_tab {
	uint32_t addr;
	uint32_t data;
};

struct pcie_tab pcie_setup_data[] = {
	{0x00000018, 0x00010100},     /* set bus, devive and function number */
	{0x00000074, 0x00000000},     /* set device capabilities */
	{0x00100010, 0x60000000},     /* PCIe Base Addr Register 0  */
	{0x00100014, 0x00000000},     /* PCIe Base Addr Register 1 */
	{0x00100018, 0x00000000},     /* PCIe Base Addr Register 2 */
	{0x0010001c, 0x00000000},     /* PCIe Base Addr Register 3 */
	{0x00100020, 0x00000000},     /* PCIe Base Addr Register 4 */
	{0x00100024, 0x00000000},     /* PCIe Base Addr Register 5 */
	{0x00100030, 0x00000000},     /* Expansion ROM address */
	{0x00000078, 0x00000000},     /* PCIe Device Control */
	{0x00100078, 0x00000000},     /* PCIe Device Control */
	{0x001000d0, 0x00000041},     /* Telling endpoint what common clock and power management states are enable */
	{0x00100004, 0x00000006},     /* PCI command register */
	{0x00000148, 0x00000001},     /* PCI enable root port */
	{0x0000020c, 0x60000000},     /* set up AXI Base address translation register */
};


/*	PCIE Setup */
void NvmeCmdQueue::pcie_setup(int drive)
{
	struct pcie_tab *p = &pcie_setup_data[0];
	uint64_t addr;
	uint64_t offset;
	unsigned int i;
	uint32_t read_data;

	LOG_DEBUG("","[%s] Enter SSD[%d]...", __func__, drive);
	offset = 0;    /* for drive 0 */

	for (i = 0; i < 15; i++) {
		addr = p->addr;
		if((i == 9)|(i == 10))
		{
			read_data = XdmaCtrlRead(addr);
			LOG_DEBUG("","add=0x%x  val=0x%x ",addr ,read_data);
		    read_data = read_data|(2<<5)|(2<<12);
		    p->data = read_data;
		}
		XdmaCtrlWrite(addr, p->data);
		read_data = XdmaCtrlRead(addr);
		LOG_DEBUG("","add=0x%x  val=0x%x",addr ,read_data);
		p++;
	}

	LOG_DEBUG("","Exit SSD[%d]", drive);
	
	return;
}

static unsigned int admin_cmd[6][16] = {
//cdw0      nsid         rsv        mptr      dptr                dw10         dw11        dw12       dw13
{0x2,       0x00000000,  0x0,0x0,   0x0,0x0,  0x50000000,0,0,0,   0x02000001,  0x0,        0x0,       0x0,  0,0},//error_information
{0x2,       0xFFFFFFFF,  0x0,0x0,   0x0,0x0,  0x50000000,0,0,0,   0x02000002,  0x0,        0x0,       0x0,  0,0},//smart_health_information
{0x2,       0xFFFFFFFF,  0x0,0x0,   0x0,0x0,  0x50000000,0,0,0,   0x02000003,  0x0,        0x0,       0x0,  0,0},//firmware_slot_information
{0x80,      0xFFFFFFFF,  0x0,0x0,   0x0,0x0,  0x00000000,0,0,0,   0x00000200,  0x0,        0x0,       0x0,  0,0}//format NVM
};
#if 0
int NvmeCmdQueue::format_nvm( int drive)
{
	int rc;
	unsigned int cmd, offset, data, mask;

	printf("\n\r[%s] 001 format_nvm %d\n", __func__, drive);
	offset = drive_get_aq_ptr(drive);
	NvmeHostWrite(ADMIN_BUFFER_ADDR_REG, offset);
	nvme_fill_buffer(&admin_cmd[3][0], 16);
	cmd = 0x2 + (drive * 0x20);
	NvmeHostWrite( 0x14, cmd);
	NvmeHostWrite( ADMIN_CONTROL_REG,
		(ADMIN_CONTROL_ENA | ADMIN_CONTROL_CES));    /* Clear Error Bit */
	if (0 == drive)
		mask = ADMIN_STATUS_SSD0;
	else
		mask = ADMIN_STATUS_SSD1;
	while (1) {
		data = NvmeHostRead(ADMIN_STATUS_REG);
		if (data & ADMIN_STATUS_ERROR) {
			printf("   Wait: SSD[%d] waiting for Admin Command to complete: 0x%x\n",
				drive, data);
//			break;
			continue;
		}
		if (data & mask) {
			rc = 0;     /* OK */
			break;
		}
//		nvme_ctrl_write(ADMIN_CONTROL_REG,
//			(ADMIN_CONTROL_ENA | ADMIN_CONTROL_CES));    /* Clear Error Bit */
		usleep(DEFAULT_WAIT_US*50);
	}
	printf("\n\r[%s] 002 format_nvm finish %d\n", __func__, drive);
//	rc = drive_exec(chnl, drive, &admin_cmd[3][0]);
	return rc;
}
#endif
int NvmeCmdQueue::format_nvm( int drive)
{
	int rc = 0;
	unsigned int cmd=0, offset=0;

	printf("\n\r[%s] 001 format_nvm %d\n", __func__, drive);
	offset = drive_get_aq_ptr(drive);
	NvmeHostWrite(ADMIN_BUFFER_ADDR_REG, offset);
	nvme_fill_buffer(&admin_cmd[3][0], 16);
	cmd = 0x2 + (drive * 0x20);
	NvmeHostWrite( 0x14, cmd);
	NvmeHostWrite( ADMIN_CONTROL_REG,
		(ADMIN_CONTROL_ENA | ADMIN_CONTROL_CES));    /* Clear Error Bit */
	printf("\n\r[%s] 002 send format cmd finish %d\n", __func__, drive);

	return rc;
}

int NvmeCmdQueue::format_nvm_check( int drive)
{
	int rc = 0;
	unsigned int data=0, mask=0;
	if (0 == drive)
		mask = ADMIN_STATUS_SSD0;
	else
		mask = ADMIN_STATUS_SSD1;
	while (1) {
		data = NvmeHostRead(ADMIN_STATUS_REG);
		if (data & ADMIN_STATUS_ERROR) {
			printf("   Wait: NVME:%d SSD[%d] waiting for Admin Command to complete: 0x%x\n",
				index_,drive, data);
			continue;
		}
		if (data & mask) {
			rc = 0;     /* OK */
			break;
		}

		usleep(DEFAULT_WAIT_US*500);
	}

	printf("\n\r[%s] 002 format_nvm finish NVME:%d\n", __func__, index_);
	return rc;
}


//wr = read:0    write:1, action_id 0~7
void NvmeCmdQueue::Operation(unsigned int wr, unsigned int action_id,
		unsigned int lba_num,   //max:4095
		unsigned int lba_h,
		unsigned int lba_l,
		unsigned int prp_h,
		unsigned int prp_l)
{
	unsigned int cmd;
	void *handle = NULL;
	cmd = (action_id<<9)| ((wr&1)<<8) | 0x10 | (wr<<16);
	/* cmd = (action_id<<9)| ((wr&1)<<8) | 0x10 | (wr&0xf) | (wr<<16); */
	/* cmd = 0x10 | (wr<<16); */

	// LOG_WARN("","prp_l 0x%x, prp_h 0x%x, lba_l 0x%x, lba_h 0x%x,  lba_num 0x%x,  cmd 0x%x", prp_l , prp_h , lba_l , lba_h ,  lba_num , cmd);

	lock_guard<mutex> lock(mutex_);
	NvmeHostWrite(0x0, prp_l);
	NvmeHostWrite(0x4, prp_h);
	NvmeHostWrite(0x8, lba_l);
	NvmeHostWrite(0xc, lba_h);
	NvmeHostWrite(0x10, lba_num);
	NvmeHostWrite(0x14, cmd);
	write_count_[action_id]++;
	read_count_[action_id]++;
}

void NvmeCmdQueue::NvmeHostWrite(int index, int value)
{
	*(nvme_addr_ + index/4) = value;
}

int NvmeCmdQueue::NvmeHostRead(int index)
{
	return *(nvme_addr_ + index/4);
}

//void NvmeCmdQueue::XdmaBarWrite(int index, int value)
//{
//	*(base_addr_ + index/4) = value;
//}
//
//int NvmeCmdQueue::XdmaBarRead(int index)
//{
//	return *(base_addr_ + index/4);
//}

void NvmeCmdQueue::XdmaCtrlWrite(int index, int value)
{
	*(xdma_addr_ + index/4) = value;
}

int NvmeCmdQueue::XdmaCtrlRead(int index)
{
	return *(xdma_addr_ + index/4);
}

} /* namespace hardware */
