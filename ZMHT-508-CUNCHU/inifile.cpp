#include "inifile.h"
namespace utility {

IniFile::IniFile(){

}
IniFile::~IniFile(){

}
int IniFile::Load(const string &fname){
    string line,comment,content;
    int ret = 0;
    release();
    iniFilePath = fname;
    ifstream ifs(iniFilePath);
    if( !ifs.is_open() ){
        errMsg = string("open ") + iniFilePath + string(" file failed.!!!!!!");
        printf("%s\n",errMsg.data());
        return -1;
    }
    IniSection * curr_section = new IniSection();
    curr_section->name = "";
    sections_vt.push_back(curr_section);
    while( getline(ifs,line) ) {
        trim(line);/* 整理一行字符串，去掉首尾空格 */
        
        if( line.length() <= 0 ) {
            continue;
        }
        
        split(line,"#",&content,&comment);/* 根据’#’ 切割 内容和注释 */

        if( content[0] == '[' ) {
            ret = update_section(content,comment,&curr_section); /* 放入容器，并更新当前段 */
        } else {
            ret = add_key_value_pair(content,comment,curr_section);/* 在当前段添加键值对 */
        }
        if( ret!=0 ) {
            ifs.close();
            return -1;
        }
    }
    ifs.close();
    return 0;
}
int IniFile::Save(){
    return SaveAs(iniFilePath);
}
int IniFile::SaveAs(const string &fname){
    string data = "";
    for(vector<IniSection*>::iterator sect = sections_vt.begin();sect!=sections_vt.end();++sect) {
        if( (*sect)->name != "" ) {
            data += string("[") + (*sect)->name + string("]");
            data += "\n";
        }
        for(vector<IniItem>::iterator item=(*sect)->items.begin();item!=(*sect)->items.end();++item) {
            data += item->key + "=" + item->value;
            data += "\n";
        }
    }
    ofstream ofs(fname);
    ofs << data;
    ofs.close();
    return 0;
}
int IniFile::GetStringValue(const string &section, const string &key, string *value){
    return get_value(section, key, value);
}
int IniFile::GetIntValue(const string &section, const string &key, int *value){
    int err;
    string strValue;
    err = get_value(section, key, &strValue);
    *value = atoi(strValue.c_str());

    return err;
}
IniSection * IniFile::getSection(const string & section){
    for(vector<IniSection *>::iterator it = sections_vt.begin(); it != sections_vt.end(); ++it) {
        if((*it)->name == section) {
            return *it;
        }
    }
    return nullptr;
}
const string & IniFile::GetErrMsg(){
    return errMsg;
}
bool IniFile::HasSection(const string &section){
    return (getSection(section) != NULL);
}
bool IniFile::HasKey(const string &section, const string &key){
    IniSection * sect = getSection(section);
    if(sect != NULL) {
        for(vector<IniItem>::iterator it=sect->begin();it!=sect->end();++it) {
            if (it->key == key) {
                return true;
            }
        }
    }
    return false;
}
int IniFile::SetStringValue(const string &section, const string &key, const string &value){
    return set_value(section, key, value);
}
int IniFile::SetIntValue(const string &section, const string &key, int value){
    char buf[64] = {0};
    snprintf(buf, sizeof(buf), "%d", value);
    return set_value(section, key, buf);
}
void IniFile::DeleteSection(const string &section){
    for(vector<IniSection*>::iterator it = sections_vt.begin(); it != sections_vt.end(); ) {
        if((*it)->name == section) {
            delete *it;
            it = sections_vt.erase(it);
            break;
        } else {
            it++;
        }
    }
}
void IniFile::DeleteKey(const string &section, const string &key){
    IniSection *sect = getSection(section);
    if(sect != NULL) {
        for(vector<IniItem>::iterator it = sect->begin(); it != sect->end();) {
            if(it->key == key) {
                it = sect->items.erase(it);
                break;
            } else {
                it++;
            }
        }
    }
}
void IniFile::release(){
    iniFilePath = "";
    for(vector<IniSection *>::iterator it=sections_vt.begin();it!=sections_vt.end();++it){
        delete (*it);
    }
    sections_vt.clear();
}
void IniFile::trim(string & str) { /* 整理一行字符串，去掉首尾空格 */
    int len = str.length();
    int i = 0;
    while( (i < len) && isspace(str[i]) && (str[i] != '\0') ) {
        i++;
    }
    if(i != 0) {
        str = string(str, i, len - i);
    }
    len = str.length();
    for (i = len - 1; i >= 0; --i) {
        if (!isspace(str[i])) {
            break;
        }
    }
    str = string(str, 0, i + 1);
}
bool IniFile::split(const string &str,const string & sep, string *pleft, string *pright){
    size_t pos = str.find(sep);
    string left, right;
    if( pos != string::npos ){
        left = string(str, 0, pos);
        right = string(str, pos+1);
        trim(left);
        trim(right);
        *pleft = left;
        *pright = right;
        return true;
    } else {
        left = str;
        right = "";
        trim(left);
        *pleft = left;
        *pright = right;
        return false;
    }
}
int IniFile::update_section(const string & content,const string & comment,IniSection **section){
    size_t index = content.find_first_of(']');
    if( index == string::npos ){
        errMsg = string("no matched ] found");
        return -1;
    }
    int len = index - 1;
    if (len <= 0) {
        errMsg = string("section name is empty");
        return -1;
    }
    string name(content, 1, len);
    trim(name);
    if( getSection(name) != nullptr ){
        errMsg = string("section ") + name + string(" already exist.!!!!!!");
        return -1;
    }
    IniSection * newSection = new IniSection();
    newSection->name = name;
    sections_vt.push_back(newSection);
    *section = newSection;
    return 0;
}
int IniFile::add_key_value_pair(const string &content,const string &comment,IniSection *section){
    string key, value;
    if(!parse(content, &key, &value)) { /* 判断不是键值对 */
        errMsg = string("parse line failed:") + content;
        return -1;
    }
    IniItem item;
    item.key = key;
    item.value = value;
    section->items.push_back(item);
    return 0;
}
int IniFile::get_value(const string &section, const string &key, string *value){
    IniSection * sect = getSection(section);
    if(sect == nullptr) {
        errMsg = string("not find the section ")+section;
        return -1;
    }
    for(vector<IniItem>::iterator it = sect->begin(); it != sect->end(); ++it) {
        if(it->key == key) {
            *value = it->value;
            return 0;
        }
    }
    errMsg = string("not find the key ") + key;
    return -1;
}
int IniFile::set_value(const string &section, const string &key, const string &value){
    IniSection * sect = getSection(section);
    if(sect==nullptr){
        sect = new IniSection();
        if(sect==nullptr){
            errMsg = string("no enough memory");
            return -1;
        }
        sect->name = section;
        if( sect->name == "" ) { /* 确保空 section 在第一个 */
            sections_vt.insert(sections_vt.begin(),sect);
        } else {
            sections_vt.push_back(sect);
        }
    }
    for(vector<IniItem>::iterator it=sect->begin();it!=sect->end();++it){
        if( it->key ==key ){
            it->value = value;
            return 0;
        }
    }
    IniItem item;
    item.key = key;
    item.value = value;
    sect->items.push_back(item);
    return 0;
}
bool IniFile::parse(const string &content, string *key, string *value){
    return split(content, "=", key, value);
}

} /*namesace ini*/
