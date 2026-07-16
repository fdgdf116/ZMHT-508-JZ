/*
 * xml_interface.h
 *
 *  Created on: Dec 18, 2018
 *      Author: zynq
 */
#include "u_single.h"
#include <string>
#include <vector>
#include <list>
#include<iostream>
#include "tinyxml.h"

#include<cassert>

#ifndef XMLPRASE_XML_INTERFACE_H_
#define XMLPRASE_XML_INTERFACE_H_

namespace xml{
using namespace std;

class XmlInterface {
public:
	XmlInterface(const char* file_path);
	virtual ~XmlInterface();

	//---------------read---------------
	int GetContentByInt(const char *XpathNode, int *number); // char short int 32bit以下的数据 都用改函数获取. 最后的数据类型由用户强制转换
	int GetContentByInt64(const char *XpathNode, unsigned long *number);
	//获取节点的值
	int GetContentByString(const char *XpathNode, string *ret_string );// 字符串类型
	int GetChildList(const char *XpathNode, list<string> *list_string); //获取某个节点的下一层子节点列表,仅一层

	//获取节点中属性的值
	int GetAttributeByInt(const char *XpathNode, const char *attribute_name, int *number);
	int GetAttributeByInt64(const char *XpathNode, const char *attribute_name ,unsigned long *number);
	int GetAttributeByString(const char *XpathNode, const char *attribute_name, string *ret_string);// 字符串类型
	int GetAttributeByArray(const char *Xpath, const char *attribute_name, vector<char> *vertor_char); //大片的二进制数据,用数组获取

	//---------------write----------------
	int SetAttributeByInt(const char *XpathNode, const char *attribute_name,int attri);
	int SetAttributeByString(const char *XpathNode, const char *attribute_name, string attri);

	int SetContentByInt(const char *XpathNode, int content);
	int SetContentByString(const char *XpathNode, string content);


private:
	TiXmlElement* GetNode(vector<string> nodelist, TiXmlElement *node, int depth, int cnt);
	TiXmlDocument *myDocument;
	TiXmlElement *rootElement;
	TiXmlNode *node;


	vector<string> PrasePath(const char *src,int *depth);
	char Asic2Char(char c);

};


}
#endif /* XMLPRASE_XML_INTERFACE_H_ */
