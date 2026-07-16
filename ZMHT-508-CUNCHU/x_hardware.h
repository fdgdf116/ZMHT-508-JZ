#ifndef XMLPRASE_HW_CONF_H_
#define XMLPRASE_HW_CONF_H_
#include "u_single.h"
#include "xml_interface.h"
#include "u_thread.h"
#include <string>
using namespace xml;
using namespace std;

class HardwareXml {
public:
	bool IsValid();
	int GetContentByInt(const char *XpathNode , int* value);
	int GetContentByInt64(const char *XpathNode, unsigned long *number);
	int GetAttributeByInt64(const char *XpathNode, const char *attribute_name ,unsigned long *number);
	int GetAttributeByInt(const char *XpathNode,const char *attribute_name,  int *number);
	int GetAttributeByString(const char *XpathNode, const char *attribute_name, string *ret_string );
	int SetAttributeByString(const char *XpathNode, const char *attribute_name, string ret_string );
	int GetAttributeByArray(const char *Xpath, const char *attribute_name, vector<char> *vertor_char);
	int GetChildList(char *XpathNode ,list<string> *list_string);
	int GetComponent(int port_index, int index);
	int GetChannelNum();
private:
	XmlInterface *xml_;
	Mutex mutex_;
	virtual ~HardwareXml();
	DECLARE_SINGLETON(HardwareXml);
};

#endif /* XMLPRASE_SEND_CONF_H_ */