#ifndef __REPLAY_H_
#define __REPLAY_H_
#include "NvmeCmdQueue.h"
#include "m_ringbuf.h"
#include "h_sgdma.h"
#include "n_relink.h"
#include <thread>
#include <atomic>
namespace mode {
using namespace hardware;
using namespace network;
class ReplayChannel {
typedef struct Send_data_head {
	int cmd_code;
	int length;
	unsigned short count;
	unsigned short index;
	unsigned int crc;
	unsigned int total_packed_num;
	unsigned int packed_num;
	unsigned int Byte;
}SendHead;
public:
    ReplayChannel(int index,int nvme_id, NvmeCmdQueue** ncq,Relink * data_socket,Relink * preview_socket);
	virtual ~ReplayChannel();
	int Init();
	int Start(int file_fd);
	int Fiber_Start(int file_fd);
	void Stop();

	int Set_Replay_Size(unsigned int replay_size);
	int Set_Replay_Flag(unsigned int flag);
	int Set_Preview_Flag(unsigned int flag);
private:
	void ThreadProc(int file_fd);
	void ThreadProc_Fiber(int file_fd);
    int index_;
	int nvme_id_;
	std::atomic<int> is_replay_{0};
	std::atomic<int> is_preview_{0};
	std::atomic<unsigned int> replay_size_{0xFFFFFFFF};
	Sgdma *	send_dma_0;
	Sgdma *	send_dma_1;
	NvmeCmdQueue ** nvme_queue_;
	unsigned int nvme_begin_sector_;
	unsigned int nvme_total_sector_;
	FpgaBuf* send_ringbuf_;
	std::thread send_th_;
	std::thread fiber_send_th_;
	std::atomic<bool> thread_interrupt_;
	int cpu_index_;
	unsigned int last_dma_count_;
	unsigned int last_nvme_count_;
	long long last_consumer_count_;
	long long last_product_count_;
	int * vir_ps1_;
	int * vir_ps2_;
	unsigned long pl_phyaddr_,ps_look_ddr1_,ps_look_ddr2_,pl_ddr_size_;
	int nvme_prp_size_;
	int unit_size_;
	Relink * send_socket_;
	Relink * preview_socket_;
};

} /*namespace mode*/

#endif /* __REPLAY_H_ */
