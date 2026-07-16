/*
 * NvmeReadFifo.h
 *
 *  Created on: 2020年11月14日
 *      Author: Administrator
 */

#ifndef SRC_HARDWARE_NVMECMDQUEUE_H_
#define SRC_HARDWARE_NVMECMDQUEUE_H_
#include "common.h"
#include <mutex>
#include <pthread.h>
namespace hardware {

typedef unsigned long NVME_SIZE;
/*
 * 一个NvmeCmdQueue对象管理2个nvme存储卡
 * 读写通过一套寄存器操作
 */
class NvmeCmdQueue {
public:
	enum{
		MAX_CHANNEL_NUM = 1,
		MAX_TRANS_SECTOR = 4096,
		NEW_SSD_MAX_TRANS_SECTOR = 256,
		MAX_TRANS_BYTES = 0x200000,
		ONCE_TRANS_MB = 2,
	};
	NvmeCmdQueue(int index, int* xdma_addr, int* nvme_addr);
	virtual ~NvmeCmdQueue();
	int Init(int set_mps);

	int N_Write2MB(NVME_SIZE start_sector, int* src_ddr_addr, int channel);
	int N_Write1MB(NVME_SIZE start_sector, int* src_ddr_addr, int channel);
	int Write2MB(int beginMB, int* src_ddr_addr, int channel);
	int Write(NVME_SIZE start_block, int num, int* dest_ddr_addr, int channel);
	int N_Read2MB(NVME_SIZE start_sector, int* dest_ddr_addr, int channel);
	int N_Read1MB(NVME_SIZE start_sector, int* dest_ddr_addr, int channel);
	int Read2MB(int beginMB, int* dest_ddr_addr, int channel);
	int Read(NVME_SIZE start_block, int num, int* dest_ddr_addr, int channel);

    int get_Write_count_num(int channel);
	int Get_SSD_size_T();
	int Get_SSD_vid();

	NVME_SIZE WriteDoneCount(int channel);
	NVME_SIZE ReadDoneCount(int channel);
	int WriteCountReset(int channel);
	int ReadCountReset(int channel);
	int Reset(int channel);
	int Get_SQ_Waiting();
	int Get_SQ_Speace();
	int format_nvm( int drive);
	int format_nvm_check( int drive);

private:
	int* xdma_addr_;
	int* nvme_addr_;
	int index_;
	int save_fd_;
	int SSD_Size_=0;
	int SSD_vid_=0;
	std::mutex mutex_;

	NVME_SIZE write_count_[MAX_CHANNEL_NUM];
	NVME_SIZE write_done_count_[MAX_CHANNEL_NUM];
	NVME_SIZE read_count_[MAX_CHANNEL_NUM];
	NVME_SIZE read_done_count_[MAX_CHANNEL_NUM];

	unsigned int g_prog_reg_;
	void Operation(unsigned int wr, unsigned int action_id,
			unsigned int lba_num,   //max:4095
			unsigned int lba_h,
			unsigned int lba_l,
			unsigned int prp_h,
			unsigned int prp_l);
	int WaitLinkUp(int drive);
	bool ssdinitdone(int drive);
	void set_ssdinitdone(int drive);
	bool ssdIOQueueUp(int drive);
	void set_ssdIOQueueUp(int drive);
	void pcie_setup(int drive);

	int nvme_init(int drive,int set_mps);
	int nvme_init2(int drive);
	void drive_write(int drive, uint32_t addr, uint32_t data);
	uint32_t drive_read(int drive, uint32_t addr);
	int drive_wait_for_ready(int drive);
	int drive_wait_for_complete(int drive);
	uint32_t drive_get_aq_ptr(int drive);
	int drive_exec(int drive, uint32_t *data);
	void drive_dump_buffer(int n);
	void save_drive_dump_buffer(int n);
	void save_log(const char *format, ...);
	int drive_set_features(int drive);
	int drive_get_features(int drive);
	int drive_send_identify(int drive);
	int drive_send_identify2(int drive);
	int create_io_queues(int drive);
	void nvme_fill_buffer(uint32_t *buffer, int size);

	void NvmeHostWrite(int index, int value);
	int NvmeHostRead(int index);
//	void XdmaBarWrite(int index, int value);
//	int XdmaBarRead(int index);
	void XdmaCtrlWrite(int index, int value);
	int XdmaCtrlRead(int index);
};

} /* namespace hardware */

#endif /* SRC_HARDWARE_NVMECMDQUEUE_H_ */
