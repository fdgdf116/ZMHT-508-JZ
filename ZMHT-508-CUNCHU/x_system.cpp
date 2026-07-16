#include "common.h"
#include "x_system.h"
#include "logger.h"

const char * ip_path = "/system/config/ip";
const char * mac_path = "/system/config/mac";

#ifdef DEBUG_X86
static const char *system_conf = "../system_conf.xml";
#else
static const char *system_conf = "system_conf.xml";
#endif

SystemConf::SystemConf() {
	xml_ = new XmlInterface(system_conf);
	mutex_.Init();
	memset(&hardware_map_,0, sizeof(hardware_map_));
}
SystemConf::~SystemConf() {
	init_ = false;
}
int SystemConf::Init(){
	if(!init_){
		init_ = true;
	}
	return 0;
}
bool SystemConf::GetMac(char *mac){
	if(mac == nullptr)
		return false;
	string mac_s;
	char tmp[100] = {0};
	int ret = xml_->GetContentByString(mac_path, &mac_s);
	if(mac_s.empty())
	{
		srand((unsigned int)time(0));
		sprintf(tmp, "00:0a:35:00:22:%x", (rand() &0xff));
	}

	strncpy(mac, mac_s.data(),18);
	LOG_WARN("","mac %s",mac);
	return true;
}


bool SystemConf::GetIp(char *ip)
{
	if(ip == nullptr)
		return false;

	string ip_s;
	MutexScopedLocker Mutex(mutex_);
	int ret = xml_->GetContentByString((char *)ip_path, &ip_s);
	if(ip_s.empty())
	{
		return false;
	}

	memcpy(ip, ip_s.data(),ip_s.size());
	ip[ip_s.size()]='\0';
	LOG_WARN("","ip %s",ip);
	return true;
}

bool SystemConf::SetIp(const char *ip)
{
	string tmp(ip);
	MutexScopedLocker Mutex(mutex_);
	if(xml_->SetContentByString((char *)ip_path,tmp) == 0)
		return true;
	else
		return false;
}

int SystemConf::GetCanId()
{
	MutexScopedLocker Mutex(mutex_);

	int can_id = 0x10;
	int ret = xml_->GetContentByInt("/system/config/can_id", &can_id);
	if(ret){
		LOG_ERROR("","get can id fail");
	}
	else{
		LOG_WARN("","Get can id 0x%x" , can_id);
	}
	return can_id;
}

string SystemConf::SoftVersion()
{
	MutexScopedLocker Mutex(mutex_);return 0;
}
string SystemConf::GetFpgaVersion()
{
	MutexScopedLocker Mutex(mutex_);return 0;

}
string SystemConf::GetHardwareVersion()
{
	MutexScopedLocker Mutex(mutex_);return 0;

}


unsigned long SystemConf::GetReservedMemSize()
{
	string path = "/system/reserved_mem/total_size";

	unsigned long l_value = 0;
	int ret = xml_->GetContentByInt64(path.data(),&l_value);
	if(ret)
		LOG_ERROR("","get %s  fail", path.data());

	return l_value;
}

int SystemConf::GetGroupNum()
{
	string path = "/system/group_num";
	int num = 0;
	int ret = xml_->GetContentByInt(path.data(),&num);
	if(ret)
		LOG_ERROR("","get %s  fail", path.data());

	return num;
}

int SystemConf::GetChannelNum()
{
	int num = 0;
	int ret = xml_->GetContentByInt("/system/channel_num",&num);
	if(ret)
		LOG_ERROR("","get /system/channel_num  fail");

	return num;
}

int SystemConf::GetStreamNum(int group_index)
{
	string path = "/system/group_" + std::to_string(group_index);
	path +="/stream_num";
	LOG_DEBUG("","get %s ",path.data());
	int num = 0;
	int ret = xml_->GetContentByInt(path.data(),&num);
	if(ret)
		LOG_ERROR("","get %s  fail", path.data());

	return num;
}

int SystemConf::GetDmaIndex(int group_index)
{
	assert(0);
	if(group_index < MAX_PORT_NUM)
	{
		return hardware_map_[group_index][0];
	}
	return FAIL;
}

int SystemConf::GetGroupIdByChannel(int channel_id)
{
	return hardware_map_[channel_id][0];
}

int SystemConf::GetCpuIndex(int group_index)
{
	string path = "/system/group_" + std::to_string(group_index);

	LOG_DEBUG("","get %s ",path.data());
	int num = 0;
	int ret = xml_->GetAttributeByInt(path.data(),"cpu", &num);
	if(ret)
		LOG_ERROR("","get %s  fail", path.data());

	return num;
}

unsigned long SystemConf::GetPortMemOffset(int port_index)
{
	string path = "/system/reserved_mem/port_" + std::to_string(port_index);
	LOG_DEBUG("","get %s ",path.data());
	unsigned long l_value = -1;
	int ret = xml_->GetAttributeByInt64(path.data(), "mem_begin", &l_value);
	if(ret)
		LOG_ERROR("","get %s /mem_begin fail", path.data());

	return l_value;
}

unsigned long SystemConf::GetStreamMemOffset(int group_index, int index)
{
	char path[512]={0};
	sprintf((char*)&path, "/system/group_%d/stream/index_%d",group_index,index);

	LOG_DEBUG("","get %s ",path);
	unsigned long l_value = -1;
	int ret = xml_->GetAttributeByInt64(path, "mem_begin", &l_value);
	if(ret)
		LOG_ERROR("","get %s /mem_begin fail", path);

	return l_value;


}

unsigned long SystemConf::GetStreamMemSize(int group_index, int index)
{
	char path[512]={0};
	sprintf((char*)&path, "/system/group_%d/stream/index_%d",group_index,index);

	LOG_DEBUG("","get %s ",path);
	unsigned long l_value = -1;
	int ret = xml_->GetAttributeByInt64(path, "mem_size", &l_value);
	if(ret)
		LOG_ERROR("","get %s /mem_size fail", path);

	return l_value;
}



int SystemConf::GetContentByInt(const char *XpathNode , int* value)
{
	int ret = xml_->GetContentByInt(XpathNode, value);
	if(ret == FAIL)
	{
		return FAIL;
	}
	return OK;
}

int SystemConf::GetAttributeByInt(const char *XpathNode, const char *attribute_name, int *number)
{
	int ret = xml_->GetAttributeByInt((char*)XpathNode,attribute_name, number);
	LOG_DEBUG("","GetAttribute %s:%s = 0x%x(%d) ", XpathNode,attribute_name, *number, *number);
	return ret;
}

int SystemConf::GetAttributeByInt64(const char *XpathNode, const char *attribute_name, unsigned long *number)
{
	int ret = xml_->GetAttributeByInt64((char*)XpathNode,attribute_name, number);
	LOG_DEBUG("","GetAttribute %s:%s = 0x%llx(%lld) ", XpathNode,attribute_name, *number, *number);
	return ret;
}

IMPLEMENT_SINGLETON(SystemConf);
