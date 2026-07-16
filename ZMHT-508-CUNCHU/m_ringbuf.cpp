#include "m_ringbuf.h"
#include "logger.h"
namespace mode {

FpgaBuf::FpgaBuf(int* start, long long size, int unit_size, int alignment){
    base_addr_ = start;
    if(unit_size >= alignment){
        unit_size_ = unit_size;
    } else {
        unit_size_ = (alignment/unit_size)*unit_size;
    }
    capacity_ = size/unit_size;
    total_size_= capacity_*unit_size;
    consumer_index_ = 0;productor_index_ = 0;
}
FpgaBuf::~FpgaBuf(){

}
void FpgaBuf::ReSize(int num){
    capacity_ = num;
	total_size_= num*unit_size_;
}
void FpgaBuf::ProductorInc(int count){
    productor_index_+=count;
}
void FpgaBuf::ConsumerInc(int count){
    consumer_index_+=count;
}
int* FpgaBuf::GetProductorAddr(){
    return base_addr_ + ((productor_index_%capacity_)*unit_size_)/4;
}
int* FpgaBuf::GetConsumerAddr(){
    return base_addr_ + ((consumer_index_%capacity_)*unit_size_)/4;
}
void FpgaBuf::Reset(){
    consumer_index_ = 0;productor_index_ = 0;
}
    
} /*namespace mode*/