#include "x_hardware.h"
#include "common.h"
#include "u_file.h"
#include "logger.h"

#ifdef DEBUG_X86
static const char *frame_conf = "../hardware.xml";
#else
static const char *frame_conf = "hardware.xml";
#endif

HardwareXml::HardwareXml()
{
	xml_ = new XmlInterface(frame_conf);
	mutex_.Init();
}

HardwareXml::~HardwareXml()
{
	if(xml_)
	{
		delete xml_;
		xml_ = NULL;
	}
	mutex_.Destroy();

}
bool HardwareXml::IsValid()
{
	int ret = 0;
	File file;
	file.Open(frame_conf, File::READ);
	if(file.GetLength() == 0)
	{
		return false;
	}
	return true;
}

int HardwareXml::GetContentByInt(const char *XpathNode , int* value)
{
	int ret = xml_->GetContentByInt(XpathNode, value);
	if(ret == FAIL)
	{
		return FAIL;
	}
	return OK;
}


int HardwareXml::GetContentByInt64(const char *XpathNode, unsigned long *number)
{
	MutexScopedLocker Mutex(mutex_);
	int ret = xml_->GetContentByInt64((char*)XpathNode,number);
	LOG_DEBUG("","GetContentByInt64 %s = 0x%llx(%lld) ", XpathNode, *number, *number);
	return ret;
}

int HardwareXml::GetChildList(char *XpathNode ,list<string> *list_string)
{
	MutexScopedLocker Mutex(mutex_);
	int ret = xml_->GetChildList(XpathNode, list_string);
	if(ret)
	{
		LOG_ERROR("","HardwareXml %s get error",XpathNode);
	}
	return ret;
}
int HardwareXml::GetAttributeByInt(const char *XpathNode, const char *attribute_name, int *number)
{

	MutexScopedLocker Mutex(mutex_);
	int ret = xml_->GetAttributeByInt(XpathNode,attribute_name, number);
	LOG_DEBUG("","GetAttribute %s:%s = 0x%x(%d) ", XpathNode,attribute_name, *number, *number);
	return ret;
}

int HardwareXml::GetAttributeByInt64(const char *XpathNode, const char *attribute_name, unsigned long *number)
{
	MutexScopedLocker Mutex(mutex_);
	int ret = xml_->GetAttributeByInt64((char*)XpathNode,attribute_name, number);
	LOG_DEBUG("","GetAttribute %s:%s = 0x%llx(%lld) ", XpathNode,attribute_name, *number, *number);
	return ret;
}


int HardwareXml::GetAttributeByString(const char *XpathNode, const char *attribute_name, string *ret_string )
{
	MutexScopedLocker Mutex(mutex_);
	int ret = xml_->GetAttributeByString((char*)XpathNode, attribute_name, ret_string);
	LOG_DEBUG("","GetAttribute %s:%s = %s ", XpathNode,attribute_name, ret_string->data());
	return ret;
}

int HardwareXml::SetAttributeByString(const char *XpathNode, const char *attribute_name, string ret_string )
{
	MutexScopedLocker Mutex(mutex_);
	int ret = xml_->SetAttributeByString((char*)XpathNode, attribute_name, ret_string);
	LOG_DEBUG("","SetAttribute %s:%s = %s ", XpathNode,attribute_name, ret_string->data());
	return ret;
}

int HardwareXml::GetAttributeByArray(const char *Xpath, const char *attribute_name, vector<char> *vertor_char)
{
	MutexScopedLocker Mutex(mutex_);
	int ret = xml_->GetAttributeByArray((char*)Xpath,attribute_name,vertor_char);
	return ret;
}

int HardwareXml::GetComponent(int port_index, int index)
{
	string path = "/configue/port_";
	path += to_string(port_index);

	MutexScopedLocker Mutex(mutex_);
	string components;
	vector<string> array;
	int ret = xml_->GetContentByString(path.data(), &components);
	if(ret == OK)
	{
		LOG_WARN("HardwareXml","%s :",components.data());
		while(components.find_first_of(":") != string::npos)
		{
			std::size_t pos = components.find_first_of(":");
			string t = components.substr(0,pos);
			LOG_WARN("HardwareXml","%s",t.data());
			array.push_back(t);
			components = components.substr(pos);
		}

		if(index < array.size())
		{
			return atoi(array[index].data());
		}

	}
	return 0;
}

int HardwareXml::GetChannelNum()
{
	int num = 0;
	int ret = xml_->GetAttributeByInt("/system/hardware/channel","num", &num);
	if(ret)
		LOG_ERROR("","get channel_num  fail");

	return num;
}

IMPLEMENT_SINGLETON(HardwareXml);