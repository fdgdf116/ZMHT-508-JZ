/*
 * xml_interface.cpp
 *
 *  Created on: Dec 18, 2018
 *      Author: zynq
 */

#include "xml_interface.h"
#include "tinyxml.h"
#include "xpath_static.h"
#include "xpath_processor.h"
#include "tinystr.h"
#include <sstream>
#include <stdio.h>
#include <stdlib.h>
//#define DEBUG
#include "logger.h"
#include "common.h"
namespace xml{

#ifdef DEBUG_X86
static const char *frame_conf = "../frame_conf.xml";
static const char *system_conf = "../system_conf.xml";
#else
static const char *frame_conf = "frame_conf.xml";
static const char *system_conf = "system_conf.xml";
#endif
using namespace TinyXPath;
using namespace std;

#define CHECKPTR(ptr) {if(ptr == 0) return FAIL;}

vector<string> XmlInterface::PrasePath(const char *src,int *depth)
{
	vector<string> des;
	string str = src;
	istringstream ss(str);
	string token;
	int i = 0;
	while (getline(ss, token, '/'))
	{
		if (i != 0){
			des.push_back(token.c_str());
			//strcpy(des[i-1], token.c_str());
			//cout << des[i-1] << " ";
		}
		i++;
	}
	*depth = i - 1;
	return des;
}


XmlInterface::XmlInterface(const char* file_name)
{
	myDocument = new TiXmlDocument();
	myDocument->LoadFile(file_name);
	rootElement = myDocument->RootElement();  //Class
	node = this->rootElement;//->FirstChildElement();
}
XmlInterface::~XmlInterface()
{
	delete myDocument;
//	delete node;
//	delete rootElement;
}

TiXmlElement* XmlInterface::GetNode(vector<string> nodelist, TiXmlElement *node, int depth, int cnt)
  {
    if (node == NULL){
      return NULL;
    }
    char member[256] = { 0 };
    strcpy(member, nodelist[cnt - 1].c_str());
    if (!strcmp(member, node->Value()))//找到结点
    {
      if (cnt == depth)
      {
        return node;
      }
      else
      {
        return GetNode(nodelist, node->FirstChildElement(), depth, ++cnt);
      }
    }
    else
    {
      for (; node; node = node->NextSiblingElement())
      {
         if (!strcmp(member, node->Value()))
          {
            if (cnt == depth)
            {
              return node;
            }
            else
            {
              return GetNode(nodelist, node->FirstChildElement(), depth, ++cnt);
            }
          }
      }
      return NULL;
    }
}


int XmlInterface::GetContentByString(const char *XpathNode, string *ret_string)
{
	//char nodeList[32][32];
	vector<string> nodeList;
	int depth = 0;
	int cnt = 1;
	if(node == nullptr)
		return FAIL;

	nodeList = PrasePath(XpathNode, &depth);
	TiXmlElement *desEle = GetNode(nodeList, this->node->ToElement(), depth, cnt);
	//delete member;
	//TiXmlElement *desEle = desNode->ToElement();
		if (desEle == NULL)
		{
			cout << "Wrong path!" << XpathNode << endl;
			return FAIL;
		}
		node = this->rootElement;
	    if (desEle->GetText() == NULL)
	    {
	      return FAIL;
	    }
		*ret_string=desEle->GetText();
		return OK;
}
	
 int XmlInterface::GetChildList(const char *XpathNode ,list<string> *list_string)
{

	list_string->clear();
	//char nodeList[32][32];
	vector<string> nodeList;
	int depth = 0;
	int cnt = 1;
	if(node == nullptr)
		return FAIL;

	nodeList = PrasePath(XpathNode, &depth);

	TiXmlElement *desEle = GetNode(nodeList, this->node->ToElement(), depth, cnt);
		if (desEle == NULL){
			cout << "Wrong path!" << XpathNode << endl;
			return FAIL;
		}
	for (TiXmlElement*p_node = desEle->FirstChildElement(); p_node; p_node = p_node->NextSiblingElement())
	{
		list_string->push_back(p_node->Value());
	}
	node = this->rootElement;
	//delete member;
	return OK;
}


int XmlInterface::GetContentByInt(const char *XpathNode , int *number)
{
	//char nodeList[32][32];
	vector<string> nodeList;
	int depth = 0;
	int cnt = 1;
	nodeList = PrasePath(XpathNode, &depth);
	if(node == nullptr)
		return FAIL;

	TiXmlElement *desEle = GetNode(nodeList, this->node->ToElement(), depth, cnt);
		if (desEle == NULL){
			cout << "Wrong path!" << XpathNode << endl;
			return FAIL;
		}
	node = this->rootElement;
	//delete member;
    if (desEle->GetText() == NULL)
    {
      return FAIL;
    }

	string s_value(desEle->GetText());
	LOG_DEBUG(""," get %s", s_value.data());
	if (s_value.find("0x") != string::npos)
	{
		sscanf(s_value.data(), "%x", number);
	}
	else
	{
		*number = atoi(desEle->GetText());
	}

	return OK;
}

int XmlInterface::GetContentByInt64(const char *XpathNode , unsigned long *number)
{
	//char nodeList[32][32];
	vector<string> nodeList;
	int depth = 0;
	int cnt = 1;
	if(node == nullptr)
		return FAIL;

	nodeList = PrasePath(XpathNode, &depth);
	TiXmlElement *desEle = GetNode(nodeList, this->node->ToElement(), depth, cnt);
		if (desEle == NULL){
			cout << "Wrong path!" << XpathNode << endl;
			return FAIL;
		}
	node = this->rootElement;
	//delete member;
    if (desEle->GetText() == NULL)
    {
      return FAIL;
    }

	string s_value(desEle->GetText());
	LOG_DEBUG(""," get %s", s_value.data());
	if (s_value.find("0x") != string::npos)
	{
		sscanf(s_value.data(), "%lx", number);
	}
	else
	{
		*number = atoll(desEle->GetText());
	}

	return OK;
}


int XmlInterface::GetAttributeByInt(const char *XpathNode, const char *attribute_name ,int *number)
{
	//char nodeList[32][32];
	vector<string> nodeList;
	int depth = 0;
	int cnt = 1;
	if(node == nullptr)
		return FAIL;

	nodeList = PrasePath(XpathNode, &depth);

	TiXmlElement *desEle = GetNode(nodeList, this->node->ToElement(), depth, cnt);
		if (desEle == NULL){
			//printf("can not find the %s\n", nodeList[depth - 1]);
			cout << "Wrong path!" << XpathNode << endl;
			return FAIL;
		}
	TiXmlAttribute* attributeOfStudent = desEle->FirstAttribute();
		if (attributeOfStudent == NULL)
		{
			cout << nodeList[depth - 1] << ":node have no " << attribute_name << " attribute" << endl;
			return FAIL;
		}
	//	printf("finish\n");
	while (attributeOfStudent)
	{
		if (strcmp(attributeOfStudent->Name(), attribute_name)==0)
		{
			node = this->rootElement;
			string s_value(attributeOfStudent->Value());
			LOG_DEBUG(""," get %s", s_value.data());
			if (s_value.find("0x") != string::npos)
			{
				sscanf(s_value.data(), "%x", number);
			}
			else
			{
				*number = atoi(attributeOfStudent->Value());
			}
			return OK;
		}
			if (attributeOfStudent->Next() == NULL){
				cout << "there is no attribute like " << attribute_name << endl;
				return FAIL;
			}
		attributeOfStudent = attributeOfStudent->Next();
	}
	printf("a there is no %s attribute\n", attribute_name);
	return FAIL;
}


int XmlInterface::GetAttributeByInt64(const char *XpathNode, const char *attribute_name ,unsigned long *number)
{
	//char nodeList[32][32];
	vector<string> nodeList;
	int depth = 0;

	int cnt = 1;
	if(node == nullptr)
		return FAIL;

	nodeList = PrasePath(XpathNode, &depth);

	TiXmlElement *desEle = GetNode(nodeList, this->node->ToElement(), depth, cnt);
		if (desEle == NULL){
			//printf("can not find the %s\n", nodeList[depth - 1]);
			cout << "Wrong path!" << XpathNode << endl;
			return FAIL;
		}
	TiXmlAttribute* attributeOfStudent = desEle->FirstAttribute();
		if (attributeOfStudent == NULL)
		{
			cout << nodeList[depth - 1] << ":node have no " << attribute_name << " attribute" << endl;
			return FAIL;
		}
	//	printf("finish\n");
	while (attributeOfStudent)
	{
		if (strcmp(attributeOfStudent->Name(), attribute_name)==0)
		{
			node = this->rootElement;
			string s_value(attributeOfStudent->Value());
			LOG_DEBUG(""," get %s", s_value.data());
			if (s_value.find("0x") != string::npos)
			{
				sscanf(s_value.data(), "%lx", number);
			}
			else
			{
				*number = atoll(attributeOfStudent->Value());
			}
			return OK;
		}
			if (attributeOfStudent->Next() == NULL){
				cout << "there is no attribute like " << attribute_name << endl;
				return FAIL;
			}
		attributeOfStudent = attributeOfStudent->Next();
	}
	printf("a there is no %s attribute\n", attribute_name);
	return FAIL;
}

int XmlInterface::GetAttributeByString(const char *XpathNode, const char *attribute_name, string *ret_string)
{
	//char nodeList[32][32];
	vector<string> nodeList;
	int depth = 0;
	int cnt = 1;
	if(node == nullptr)
		return FAIL;
	nodeList = PrasePath(XpathNode, &depth);
	TiXmlElement *desEle = GetNode(nodeList, this->node->ToElement(), depth, cnt);
	//delete member;
	if (desEle == NULL){
		//printf("can not find the %s\n", nodeList[depth-1]);
		cout << "Wrong path!" << XpathNode << endl;
		return FAIL;
	}
	TiXmlAttribute* attributeOfStudent = desEle->FirstAttribute();
	if (desEle->FirstAttribute() == NULL){
		//printf("the %s have no attr\n",nodeList[depth-1]);
		cout << nodeList[depth - 1] << ":node have no " << attribute_name << " attribute" << endl;
		return FAIL;
	}
	while (attributeOfStudent)
	{
		if (strcmp(attributeOfStudent->Name(), attribute_name) == 0)
		{
			node = this->rootElement;
			*ret_string = attributeOfStudent->Value();
			return OK;
		}
			if (attributeOfStudent->Next() == NULL){
				cout << "there is no attribute like " << attribute_name << endl;
				return FAIL;
			}
		attributeOfStudent = attributeOfStudent->Next();
	}
	//printf("at %s Node there is no %s attribute\n", XpathNode, attribute_name);
	return FAIL;
}


int XmlInterface::GetAttributeByArray(const char *Xpath, const char *attribute_name, vector<char> *v_param)
{
	v_param->clear();
	//char nodeList[32][32];
	vector<string> nodeList;
	int depth = 0;
	int cnt = 1;
	if(node == nullptr)
		return FAIL;
	nodeList = PrasePath(Xpath, &depth);
	TiXmlElement *desEle = GetNode(nodeList, this->node->ToElement(), depth, cnt);
	//delete member;
		//CHECKPTR(desEle->FirstAttribute());
		if (desEle == NULL){
			cout << "Wrong path!" << Xpath << endl;
			return FAIL;
		}
	TiXmlAttribute* attributeOfStudent = desEle->FirstAttribute();
		if (desEle->FirstAttribute() == NULL){
			cout << nodeList[depth - 1] << ":node have no " << attribute_name << " attribute" << endl;
			return FAIL;
		}
	while (attributeOfStudent)
	{
		if (strcmp(attributeOfStudent->Name(), attribute_name) == 0)
		{
			//return attributeOfStudent->Value();
			char mid[256];
			strcpy(mid, attributeOfStudent->Value());
			int i = 0;

			while (mid[i]!='\0')
			{
				v_param->push_back(Asic2Char(mid[i]));
				i++;
			}
				node = this->rootElement;
				return OK;
		}
			if (attributeOfStudent->Next() == NULL){
				cout << "there is no attribute like " << attribute_name << endl;
				return FAIL;
			}
		attributeOfStudent = attributeOfStudent->Next();
	}
	node = this->rootElement;
		return FAIL;
}
int XmlInterface::SetAttributeByInt(const char *XpathNode, const char *attribute_name,int attri)
{
	//char nodeList[32][32];
	vector<string> nodeList;
	int depth = 0;
	int cnt = 1;
	if(node == nullptr)
		return FAIL;
	nodeList = PrasePath(XpathNode, &depth);

	TiXmlElement *desEle = GetNode(nodeList, this->node->ToElement(), depth, cnt);
	//delete member;
		if (desEle == NULL)
		{
			cout << "Wrong path!" << XpathNode << endl;
			return FAIL;
		}
	TiXmlAttribute* attributeOfStudent = desEle->FirstAttribute();
	//printf("finish\n");
	while (attributeOfStudent)
	{
		if (strcmp(attributeOfStudent->Name(), attribute_name) == 0)
		{
			string inter = std::to_string(attri);
			attributeOfStudent->SetValue(inter.data());
			this->myDocument->SaveFile();
			node = this->rootElement;
			return OK;
			}
			if (attributeOfStudent->Next() == NULL)
			{
				cout << "there is no attribute like " << attribute_name << endl;
				return FAIL;
		}
//		CHECKPTR(attributeOfStudent->Next());
		attributeOfStudent = attributeOfStudent->Next();
	}
	node = this->rootElement;
	return FAIL;
}
int XmlInterface::SetAttributeByString(const char *XpathNode, const char *attribute_name, string attri)
{
	//char nodeList[32][32];
	vector<string> nodeList;
	int depth = 0;
	int cnt = 1;
	if(node == nullptr)
		return FAIL;
	nodeList = PrasePath(XpathNode, &depth);
		//this->node = this->node->Parent();
	TiXmlElement *desEle = GetNode(nodeList, this->node->ToElement(), depth, cnt);
	//delete member;
		if (desEle == NULL){
			cout << "Wrong path!" << XpathNode << endl;
			return FAIL;
		}
		//CHECKPTR(desEle->FirstAttribute());
	TiXmlAttribute* attributeOfStudent = desEle->FirstAttribute();
	//printf("finish\n");
	while (attributeOfStudent)
	{
		if (strcmp(attributeOfStudent->Name(), attribute_name) == 0)
		{
		/*	char attri_string[128];
			_itoa(attri, attri_string, 10);*/
			attributeOfStudent->SetValue(attri.c_str());
			this->myDocument->SaveFile();
			node = this->rootElement;
			return OK;
			//return atoi(attributeOfStudent->Value());

		}
			if (attributeOfStudent->Next() == NULL){
				cout << "there is no attribute like " << attribute_name << endl;
				return FAIL;
			}
		attributeOfStudent = attributeOfStudent->Next();
	}
	node = this->rootElement;
	return FAIL;
}


int XmlInterface::SetContentByInt(const char *XpathNode, int content)
{
	//char nodeList[32][32];
	vector<string> nodeList;
	int depth = 0;
	int cnt = 1;
	if(node == nullptr)
		return FAIL;
	nodeList = PrasePath(XpathNode, &depth);
	TiXmlElement *desEle = GetNode(nodeList, this->node->ToElement(), depth, cnt);
		if (desEle == NULL){
			cout << "Wrong path!" << XpathNode << endl;
			return FAIL;
		}
	desEle->Clear();
	string inter = std::to_string(content);
	TiXmlText *pvalue = new TiXmlText(inter.data());
	desEle->LinkEndChild(pvalue);
	this->myDocument->SaveFile();
	node = this->rootElement;
	return OK;
}

int XmlInterface::SetContentByString(const char *XpathNode, string content)
{
	//char nodeList[32][32];
	vector<string> nodeList;
	int depth = 0;
	int cnt = 1;
	if(node == nullptr)
		return FAIL;
	nodeList = PrasePath(XpathNode, &depth);
		//this->node = this->node->Parent();

	TiXmlElement *desEle = GetNode(nodeList, this->node->ToElement(), depth , cnt);

		if (desEle == NULL){
			cout << "Wrong path!" << XpathNode << endl;
			return FAIL;
		}
	desEle->Clear();
	TiXmlText *pvalue = new TiXmlText(content.c_str());
	desEle->LinkEndChild(pvalue);
	this->myDocument->SaveFile();
	node = this->rootElement;
	return OK;
}

char XmlInterface::Asic2Char(char c)
{
	if(c >= '0' && c <= '9')
		return c-'0';

	if(c >='A' && c <='F')
		return c-'A'+10;

	if(c >='a' && c <='f')
		return c-'a'+10;

	return 0;
}

}
