#ifndef __PREVIEW_MAN_H_
#define __PREVIEW_MAN_H_

#include "u_single.h"
#include <thread>
#include "n_event.h"
#include "n_relink.h"
#include "h_sgdma.h"
#include "x_hardware.h"
#include "h_fpga.h"
#include "m_ringbuf.h"
#include "m_record.h"
#include <atomic>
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
namespace mode {
using namespace std;
using namespace network;
using namespace hardware;
class PreviewChannel {
public:
    PreviewChannel();
    virtual ~PreviewChannel();
    int Init(Relink * send_socket,RecordChannel ** record_channel);
    int Set_preview_channel(int channel_num);
    void Start();
    void Stop();
private:
    void PreviewProc();
    int index_;
    RecordChannel ** record_;
    InputInterface * input_; 
    Relink * send_socket_;
    std::thread preview_thread_;
    std::atomic<bool> thread_interrupt_;
    int dma_count_[8];
    int * viraddr_base_1_[8];
    int * viraddr_base_2_[8];
    unsigned long pl_phyaddr_,ps_phyaddr_,ddr_size_;
	int unit_size_;
};

} /* namespace mode */

#endif /* __PREVIEW_MAN_H_ */