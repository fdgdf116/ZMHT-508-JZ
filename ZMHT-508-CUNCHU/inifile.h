#include <vector>
#include <algorithm>
#include <string>
#include <string.h>
#include <stdlib.h>
#include <stdio.h>
#include <ctype.h>
#include <iostream>
#include <fstream>
namespace utility {
using namespace std;
struct IniItem {
    string key;
    string value;
};
struct IniSection {
    vector<IniItem>::iterator begin() {
        return items.begin();
    }
    vector<IniItem>::iterator end() {
        return items.end();
    }
    vector<IniItem> items;
    string name;
};
class IniFile {
public:
    IniFile();
    ~IniFile();
    int Load(const string &fname);
    int Save();
    int SaveAs(const string &fname);
    int GetStringValue(const string &section, const string &key, string *value);
    int GetIntValue(const string &section, const string &key, int *value);
    IniSection *getSection(const string &section = "");
    const string &GetErrMsg();

    bool HasSection(const string &section);
    bool HasKey(const string &section, const string &key);

    int SetStringValue(const string &section, const string &key, const string &value);
    int SetIntValue(const string &section, const string &key, int value);

    void DeleteSection(const string &section);
    void DeleteKey(const string &section, const string &key);
private:
    void release();
    static void trim(string &str);
    bool split(const string &str, const string & sep, string *pleft, string *pright);
    int update_section(const string & content,const string & comment,IniSection **section);
    int add_key_value_pair(const string &content,const string &comment,IniSection *section);
    int get_value(const string &section, const string &key, string *value);
    int set_value(const string &section, const string &key, const string &value);
    bool parse(const string &content, string *key, string *value);
    vector<IniSection *> sections_vt;
    string iniFilePath;
    string errMsg;
};

} /* namespace ini */