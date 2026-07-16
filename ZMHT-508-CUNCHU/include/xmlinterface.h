// xmlinterface.h : 
//	create data:2018-12-29
//	author:fsh
//
#ifndef _XMLINTERFACE_H_
#define _XMLINTERFACE_H_
#include<iostream>
#include<string>
#include<list>
#include<vector>
#include<cassert>

#define CHECKPTR(ptr) {assert(ptr!=0);}

using namespace std;

class XmlInterface {
public:
	XmlInterface(const char* file_path);
	virtual ~XmlInterface();


	//---------------read---------------
	int GetContentByNum(char *XpathNode); // char short int 32bit以下的数据 都用改函数获取. 最后的数据类型由用户强制转换
	//获取节点的值
	string GetContentByString(char *XpathNode);// 字符串类型
	list<string> GetChildList(char *XpathNode); //获取某个节点的下一层子节点列表,仅一层

	//获取节点中属性的值
	int GetAttributeByInt(char *XpathNode, char *attribute_name);
	string GetAttributeByString(char *XpathNode, char *attribute_name);// 字符串类型
	vector<char> verctor_GetAttributeByName(char *Xpath, char *attribute_name); //大片的二进制数据,用数组获取
	
	//---------------write----------------
	int SetAttributeByInt(char *XpathNode, char *attribute_name,int attri);
	int SetAttributeByString(char *XpathNode, char *attribute_name, string attri);

	int SetContentByInt(char *XpathNode, int content);
	int SetContentByString(char *XpathNode, string content);


private:
	TiXmlElement* GetNode(char *nodelist, TiXmlElement *node, int dep, int cnt);
	TiXmlDocument *myDocument;
	TiXmlElement *rootElement;
	TiXmlNode *node;

	
};
#endif