#ifndef __DMA_DRIVER_H_
#define __DMA_DRIVER_H_
/*********************************************************
同时支持多个设备的驱动程序，所有函数都可以重入。
同步机制：
用户线程非阻塞，pose一个准备好的description到kernel后，开始查询内核中已经完成了多少dma，并开始更新保留内存中的数据。
驱动采用异步机制，用于等待tx完成的completion，并提供查询接口，供用户态查询。
内存：
sgdma描述符表，由用户app进行组合并发给kernel driver
void* mmap(NULL, RESERVE_MEM_SIZE, PROT_READ | PROT_WRITE, MAP_SHARED, tx_proxy_fd, 0);
return value 物理上连续的保留内存的虚拟地址
RESERVE_MEM_SIZE 单通道dma的保留内存大小， 由用户态管理类分配
*******************************************************/
#if 1

enum DMA_PROXY_MODE{
	DMA_MODE_PL = 0x1, 					/* dma访问Pl地址 */
	DMA_MODE_PS = 0x10,					/* dma访问ps地址 */
	DMA_MODE_ONE = 0x100,
	DMA_MODE_COUPLING = 0x1000,			/* dma控制双ddr */
	DMA_MODE_NULL
};

typedef struct {
	int type;
	unsigned long data;				/* 第二个地址 */
} dma_mode_info_t;


typedef struct {
	int entry_num;
	unsigned long addr_entry;
	unsigned long entry_length;
} dma_info_packet;


#define MAGIC_CHAR 'X'
#define IO(S,N) (S<<8 | (N&0xff))

#define PORT_RESET 			_IO(MAGIC_CHAR,	0x01)
#define STOP 				_IO(MAGIC_CHAR,	0x02)
#define GET_SEND_DONE 		_IO(MAGIC_CHAR,	0x03)
#define GET_RECV_DONE 		_IO(MAGIC_CHAR,	0x04)
#define FLUSH_CACHE 		_IO(MAGIC_CHAR, 0x05)
#define GET_DMA_COUNT 		_IO(MAGIC_CHAR, 0x06)
#define SET_DMA_BD_OFFSET 	_IO(MAGIC_CHAR, 0x07)
#define SET_DMA_MODE 		_IOW(MAGIC_CHAR, 0x08, dma_mode_info_t)

#else
#define PACKET_NUM		1024

#define ENTRY_NUM 256 //keep the same with kernel driver
typedef struct {
	int index;// packet index
	int entry_num; // how many vaild addr in addr_entry[]
	long long addr_entry[ENTRY_NUM];  // pcie addr
	long long entry_length[ENTRY_NUM];
} dma_info_packet;

#define DMA_MAGIC_NUM  0xd500

#define PROXY_OK 0
#define PROXY_ERROR  (DMA_MAGIC_NUM|0x1)
#define PROXY_TIMEOUT  (DMA_MAGIC_NUM|0x2)
#define PROXY_EMPTY  (DMA_MAGIC_NUM|0x3)
#define PROXY_UNKNOW (DMA_MAGIC_NUM|0x4)
#define PROXY_FULL (DMA_MAGIC_NUM|0x5)

#define IO(S,N) (S<<8 | (N&0xff))

#define TRANSFER IO('X',0)
#define DATA_MEM_INIT IO('X',1)
#define PACKET_MEM_INIT IO('X',2)
#define GET_SEND_DONE IO('X',3)
#define GET_RECV_DONE IO('X',4)
#define PORT_RESET IO('X',5)
#define STOP IO('X',6)

#define FLUSH_CACHE IO('X',8)
#endif
#endif /* __DMA_DRIVER_H_ */