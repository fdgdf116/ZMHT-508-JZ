#ifndef __SGDMA_H_
#define __SGDMA_H_
#include "dma_driver.h"
#include <sys/types.h>
#include <atomic>

namespace hardware {

class Sgdma {
public:
	enum{MM2S = 0x1,S2MM = 0x2,};
	Sgdma(int index, int direction);
	virtual ~Sgdma();
	int Init();
	void DeInit();
	void * GetReversedMem(){return data_addr_;};
	void StartDma();
	void StopDma();
	void ResetDma();
	unsigned int GetSendCount();
	unsigned int GetRecvCount();
	void NewDmaInfo(dma_info_packet* info, int index); //desciptor_index
	int InsertEntry(dma_info_packet* info, int* entry, int length);
	int SendDmaInfo(dma_info_packet* info);
	int SelectBlock();
	void FlushCache(size_t offset);
	void SetDmaMode(int chn_id, unsigned long dma_addr);
private:
    void * data_addr_;	
	int index_;
	int fd_;
	int direction_;
	std::atomic<bool> interrupt_;
	unsigned long  cma_size_;	
};

} /*namespace hardware*/

#endif /* __SGDMA_H_ */