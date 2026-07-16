#ifndef XMLPRASE_SYSTEM_CONF_H_
#define XMLPRASE_SYSTEM_CONF_H_
#include "u_single.h"
#include <string>
#include "xml_interface.h"
#include "u_thread.h"
using namespace xml;
using namespace std;

class SystemConf {
public:

	enum{
		MAX_PORT_NUM = 32,
	};

	virtual ~SystemConf();

	int Init();
	bool GetMac(char *mac);
	int GetCanId();
	bool GetIp(char *ip);
	bool SetIp(const char *ip);
	string SoftVersion();
	string GetFpgaVersion();
	string GetHardwareVersion();

	unsigned long GetReservedMemSize();
	int GetGroupNum();
	int GetChannelNum();
	int GetStreamNum(int group_index);
	int GetDmaIndex(int group_index);
	int GetCpuIndex(int group_index);
	int GetGroupIdByChannel(int channel_id);

	unsigned long GetPortMemOffset(int port_index);
	unsigned long GetStreamMemOffset(int port_index, int stream_index);
	unsigned long GetStreamMemSize(int port_index, int stream_index);

	int GetContentByInt(const char *XpathNode , int* value);
	int GetAttributeByInt(const char *XpathNode,const char *attribute_name,  int *number);
	int GetAttributeByInt64(const char *XpathNode, const char *attribute_name ,unsigned long *number);

private:
	XmlInterface *xml_;
	Mutex mutex_;
	bool init_;
	int hardware_map_[MAX_PORT_NUM][2];// [channel_num][group_num]
	int channel_num_;
	int dma_num_;
	int fpga_port_num_;
	DECLARE_SINGLETON(SystemConf);
};

#endif /* XMLPRASE_SYSTEM_CONF_H_ */
