#ifndef __RECORD_H_
#define __RECORD_H_
#include "m_ringbuf.h"
#include "h_sgdma.h"
#include "NvmeCmdQueue.h"
#include <thread>
#include <future>
namespace mode {
using namespace hardware;
class RecordChannel {
public:
    RecordChannel(int index,int nvme_id,NvmeCmdQueue** ncq,unsigned int bd_count);
	virtual ~RecordChannel();
	int Init();
	int Start(int fd);
	int Stop();
	int is_Stop();
	int GetDmaRecvCount();
	int Set_record_flag_(int file_fd);
	int Get_Record_thread_is_alive();
private:
	int OneFileProc(int fd);
    int index_;
	int nvme_id_;
	int file_fd_ = -1;
	int is_record_;
	int nvme_prp_size_ = 0;
	unsigned int BD_COUNT;
	Sgdma * dma0_;
	Sgdma * dma1_;
	int dma_count_;
	NvmeCmdQueue ** nvme_queue_;
	FpgaBuf * recv_ringbuf_;
	int cpu_index_;
	unsigned int nvme_begin_sector_;
	unsigned int nvme_total_sector_;
	std::thread recv_th_;
	std::future<int> fur_;
	std::atomic<bool> thread_interrupt_;
	int current_start_;
	int current_size_;
	int * viraddr_base_;
	unsigned long pl_phyaddr_,ps_phyaddr_,ddr_size_;
	int unit_size_;
};

} /*namespace mode*/

#endif /* __RECORD_H_ */