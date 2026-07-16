#ifndef __RINGBUF_H_
#define __RINGBUF_H_
#include <atomic>

namespace mode {

class FpgaBuf {
public:
    enum{DMA_ALIGNMENT = 0x20000,};
    FpgaBuf(int* start, long long size, int unit_size, int alignment = FpgaBuf::DMA_ALIGNMENT);
	virtual ~FpgaBuf();
    void ReSize(int num);
	void ProductorInc(int count = 1);
	void ConsumerInc(int count = 1);
	int* GetProductorAddr();
	int* GetConsumerAddr();
    int GetCapacity(){return capacity_;};
	int GetUnitSize(){return unit_size_;};
	int GetFreeCount(){return capacity_ - (productor_index_ - consumer_index_);}
    void Reset();
private:
	int* base_addr_;
	long long total_size_;
	int unit_size_;
	std::atomic<long long> productor_index_;
	std::atomic<long long> consumer_index_;
	long long capacity_;
};

} /*namespace mode*/

#endif /* __RINGBUF_H_ */