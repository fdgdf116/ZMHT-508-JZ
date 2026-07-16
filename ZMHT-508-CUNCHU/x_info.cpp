#include "x_info.h"
#include "common.h"
#include "logger.h"
#include <vector>
#include <string>
#include <map>
#include <memory>
namespace xml {
using namespace std;
using namespace utility;
const char* ini_path = "fileinfo.ini";

IMPLEMENT_SINGLETON(StorageInfo)

StorageInfo::StorageInfo(){
    if(ini_.Load(ini_path)){
        LOG_WARN("","new fileinfo.ini");
        system("cp fileinfo.ini.bak fileinfo.ini;sync");
        if(ini_.Load(ini_path))
            LOG_FATAL("","Load %s fail !!!", ini_path);
    }
    disk_num_ = 0;
    ini_.GetIntValue("SYSTEM", "channel_num", &disk_num_);/* disk_num_=3 */
}
StorageInfo::~StorageInfo(){

}
/* 通过channel号传出参数:total,free,dirty */
int StorageInfo::GetPartitionInfo(int channel, int *total, int *free, int *dirty){
    string section("CHANNEL_");
	section += to_string(channel);
    if(ini_.HasSection(section)){
        ini_.GetIntValue(section,"total_space", total);
		ini_.GetIntValue(section,"free_space", free);
		ini_.GetIntValue(section,"dirty_space", dirty);
		return OK;
    }
    return FAIL;
}
/* 通过channel号传出参数:size */
int StorageInfo::GetFreeSize(int channel, int* size){
    string section("CHANNEL_");
	section += to_string(channel);
	if(ini_.HasSection(section)){
		ini_.GetIntValue(section, "free_space", size);
		return OK;
	}
	return FAIL;
}
/* 通过channel号传出参数:begin */
int StorageInfo::GetFreeBegin(int channel, int* begin){
    string section("CHANNEL_");
	section += to_string(channel);
	if(ini_.HasSection(section)){
		ini_.GetIntValue(section, "free_begin", begin);
		return OK;
	}
	return FAIL;
}
/* 通过channel号传出参数:file_num */
int StorageInfo::GetFileNum(int channel, int* file_num){
    string section("CHANNEL_");
	section += to_string(channel);
	if(ini_.HasSection(section)){
		ini_.GetIntValue(section, "file_num", file_num);
		return OK;
	}
	return FAIL;
}
int Split(string &str, char c, vector<string>& array){
    int pos = 0,begin = 0;
    while(1) {
        pos = str.find_first_of(c,begin);
        if(pos == string::npos) { /* npos 应该是结尾的意思 */
            string tmp = str.substr(begin, string::npos);
            array.push_back(tmp);
            break;
        }
        string tmp = str.substr(begin, pos-begin);
        array.push_back(tmp);
		begin = pos+1;
    }
    return 0;
}
/* 通过channel号和file_id号 传出参数:FileInfo */
int StorageInfo::GetFileInfo(int channel, int file_id, FileInfo* info){
    string section("CHANNEL_");
	section += to_string(channel);
	string file_index("file_");
	file_index += to_string(file_id);
    if(ini_.HasSection(section)) {
        if(ini_.HasKey(section, file_index)) {
            string tmp;
            ini_.GetStringValue(section,file_index,&tmp);
            vector<string> array;
            Split(tmp, '|', array);
            if(array.size() == 5){
                info->name = array[0];
				info->start = atoi(array[1].data());
				info->end = atoi(array[2].data());
				info->data= array[3];
				info->time= array[4];
				return OK;
            }
            LOG_ERROR("","[%s] %s formate error", section.data(), file_index.data());
            return FAIL;
        }
        LOG_ERROR("","[%s] has no key %s", section.data(), file_index.data());
		return FAIL;
    }
    LOG_ERROR("","no [%s] ", section.data());
	return FAIL;
}
/* 清空所有通道信息 */
int StorageInfo::ResetPartition(){
    for(int i=0; i < disk_num_; i++){
		ResetPartition(i);
	}
    ini_.DeleteSection((string)("FILE_LIST"));
	ini_.SetIntValue((string)("FILE_LIST"), "file_num", 0);
	return OK;
}
/* 将某channel恢复到初始状态 */
int StorageInfo::ResetPartition(int channel){
    string section("CHANNEL_");
	section += to_string(channel);
    int total;
    if(ini_.HasSection(section)) {
        ini_.GetIntValue(section, "total_space", &total);
        ini_.DeleteSection(section);
        ini_.SetIntValue(section, "total_space", total);
		ini_.SetIntValue(section, "free_space", total);
		ini_.SetIntValue(section, "free_begin", 0);
		ini_.SetIntValue(section, "dirty_space", 0);
		ini_.SetIntValue(section, "file_num", 0);
		ini_.Save();
		return OK;
    }
    return FAIL;
}
/* 在某通道增加一个文件的信息 */
int StorageInfo::AddFile(int channel, int id ,const char* name, int start, int end){
    int ret = 0;
    string section("CHANNEL_");
	section += to_string(channel);
    if(ini_.HasSection(section)) {
        time_t tNow = 0;
        time(&tNow);
        tNow+= 3600*8;
        struct tm tmNow;
        memset(&tmNow, 0 , sizeof(tmNow));
        localtime_r(&tNow,&tmNow);
        char value[256]={0};
        snprintf((char*)&value, 256, "%s|%d|%d|%d.%d.%d|%d:%d:%d", name, start, end, tmNow.tm_year+1900,tmNow.tm_mon+1,tmNow.tm_mday,tmNow.tm_hour,tmNow.tm_min,tmNow.tm_sec);
        
        string file_id("file_");
        file_id += to_string(id);
        ini_.SetStringValue(section, file_id, value); /*添加file信息完成*/
        LOG_DEBUG("","KEY %s value %s", file_id.data(), value);
        int file_num = 0;
        ret = ini_.GetIntValue(section,"file_num",&file_num);
        if(ret){
			LOG_FATAL("","get %s file_num fail 0x%x", section.data(),ret);
			return FAIL;
		}
        ret = ini_.SetIntValue(section,"file_num",file_num+1);/*修改文件数*/
        int free_space = 0, free_begin = 0;
        ret = ini_.GetIntValue(section,"free_space",&free_space);
        ret = ini_.GetIntValue(section,"free_begin",&free_begin);
        free_space -= (end-start);  /* 修改free_space */
        free_begin = end;           /* 修改free_begin */
        ret = ini_.SetIntValue(section,"free_space",free_space);
        ret = ini_.SetIntValue(section,"free_begin",free_begin);
        ini_.Save();
        return OK;
    }
    return OK;
}
/* 创建某通道的第一个文件 */
int StorageInfo::NewRecycilFile(int channel, const char* name, int start, int end){
    int ret = OK;
	string section("CHANNEL_");
	section += to_string(channel);
	if(ini_.HasSection(section)){
		 time_t tNow = 0;
		 time(&tNow);
		 tNow+= 3600*8;
		 struct tm tmNow;
		 memset(&tmNow, 0 , sizeof(tmNow));
		 localtime_r(&tNow,&tmNow);

		 char value[256]={0};
		 snprintf((char*)&value, 256, "%s|%d|%d|%d.%d.%d|%d:%d:%d", name, start, end, tmNow.tm_year+1900,tmNow.tm_mon+1,tmNow.tm_mday,tmNow.tm_hour,tmNow.tm_min,tmNow.tm_sec);
		 string file_id("file_0");
		 ini_.SetStringValue(section, file_id, value);
		 ret = ini_.SetIntValue(section,"file_num",1);
		 int free_space =0;
		 ret = ini_.GetIntValue(section,"free_space",&free_space);
		 free_space -= end;
		 ret = ini_.SetIntValue(section,"free_space",free_space);
		 ret = ini_.SetIntValue(section,"free_begin",0);
		 ini_.Save();
		 return OK;
	}
	return FAIL;
}
/* 比如现在是 file_6 则 return 7; */
int StorageInfo::CreatFileId(int channel){
    int ret = OK;
	string section("CHANNEL_");
	section += to_string(channel);
    if(ini_.HasSection(section)){
        int file_num = 0;
        int ret = ini_.GetIntValue(section,"file_num",&file_num);
        if(ret){
            LOG_FATAL("","get FILE_LIST file_num fail 0x%x", ret);
            return FAIL;
        }
        if(file_num > 0) {
            IniSection *sec = ini_.getSection(section);
            IniItem last_item = sec->items.back();
            string num = last_item.key.substr(5,string::npos);
            return atoi(num.data())+1;
        }
    }
    return 0;
}
/* 根据FILE_LIST下的file_num数目 判断每个通道中都有该文件的部分，则分别去每个部分删除该文件ip所对应的文件数据 */
int StorageInfo::DeleteFile(int file_id){
    string str_file_id("file_");
	str_file_id += to_string(file_id);

	if(ini_.HasKey("FILE_LIST",str_file_id)){
		ini_.DeleteKey("FILE_LIST", str_file_id);
		int file_num = 0;
		ini_.GetIntValue("FILE_LIST",(string)("file_num"), &file_num);
		if(file_num > 0)
			file_num--;
		ini_.SetIntValue("FILE_LIST",(string)("file_num"), file_num);

		for(int i=0; i < disk_num_; i++){
			DeleteFile(i, file_id);
		}
	}
    return 0;
}
/* 删除某通道中的文件信息，此信息可能是某个文件的一部分 */
int StorageInfo::DeleteFile(int channel, int file_id){
    string section("CHANNEL_");
	section += to_string(channel);
	string str_file_id("file_");
	str_file_id += to_string(file_id);
    if(ini_.HasSection(section)){
        FileInfo info;int free_space = 0,free_begin=0;
        GetFileInfo(channel,file_id,&info);
        ini_.GetIntValue(section,"free_space",&free_space);
        ini_.GetIntValue(section,"free_begin",&free_begin);
        free_space += (info.end-info.start);  /* 修改free_space */
        free_begin = info.start;           /* 修改free_begin */
        ini_.SetIntValue(section,"free_space",free_space);
        ini_.SetIntValue(section,"free_begin",free_begin);
		ini_.DeleteKey(section, str_file_id);
		int file_num = 0;
		ini_.GetIntValue(section,(string)("file_num"), &file_num);
		if(file_num > 0)
			file_num--;
		ini_.SetIntValue(section,(string)("file_num"), file_num);
		ini_.Save();
	}
	return OK;
}
int StorageInfo::Flush(){
    ini_.Save();
	return OK;
}
std::string StorageInfo::GetRecordMode(){
    string mode;
	int ret = ini_.GetStringValue(string("SYSTEM"), string("record_mode"), &mode);
    if(ret){
		LOG_ERROR("","no record_mode in fileinfo.ini");
	}
	return mode;
}
int StorageInfo::SetRecordMode(std::string mode){
    int ret = ini_.SetStringValue(string("SYSTEM"), string("record_mode"), mode);
	if(ret){
		LOG_ERROR("","set record mode error");
		return FAIL;
	}
	return OK;
}
/* 计算出文件在三个通道存储的总和，并设置第一层级的文件信息 */
int StorageInfo::UpdateFileList(int id){
    int file_num = 0;int ret = 0;
    if( GetRecordMode() == "file" ) {
        ret = ini_.GetIntValue("FILE_LIST","file_num",&file_num);
    }
    ret = ini_.SetIntValue("FILE_LIST","file_num",file_num+1);
    unsigned int file_size = 0;
    for(int i=0; i < disk_num_; i++){/* 统计几个通道存储文件总大小 */
        FileInfo info;
		ret = GetFileInfo(i, id, &info);
        if(ret == OK) {
            if(info.end < info.start) {
                int total = 0, free = 0, dirty = 0;
				GetPartitionInfo(i,&total, &free, &dirty);
				file_size += total;
            }
            file_size += info.end - info.start;
        }
    }
    string file_id("file_");
    file_id += to_string(id);
    string name("name_");
    name += to_string(id);
    time_t tNow = 0;
    time(&tNow);
    tNow+= 3600*8;
    struct tm tmNow;
    memset(&tmNow, 0 , sizeof(tmNow));
    localtime_r(&tNow,&tmNow);
    char value[256]={0};
    snprintf((char*)&value, 256, "%s|%d|%d.%d.%d|%d:%d:%d", name.data(), file_size, tmNow.tm_year+1900,tmNow.tm_mon+1,tmNow.tm_mday,tmNow.tm_hour,tmNow.tm_min,tmNow.tm_sec);
    LOG_DEBUG("","KEY %s value %s", file_id.data(), value);
    ret = ini_.SetStringValue("FILE_LIST", file_id, value);
    return OK;
}
/* 重排通道中的文件顺序和文件位置 */
int StorageInfo::RecycleFile(int channel, std::function<int(int, int, int)> handle){
    string section("CHANNEL_");
	section += to_string(channel);
    map<int, shared_ptr<FileInfo>, less<int>> file_map;
    IniSection *sec = ini_.getSection(section);
	auto iter = sec->begin();
    vector<string> old_id;
    for (; iter != sec->end(); ++iter) {
        IniItem it = *iter;
        if ((it.key.find("file_") == string::npos)|| (it.key.compare("file_num") == 0)){
			//跳过前面不是file_x的部分
			continue;
		}
        shared_ptr<FileInfo> info_ptr(new FileInfo);
        old_id.push_back(it.key); /* file_0 file_1 file_2 */
        vector<string> array;
        Split(it.value, '|', array);/* cycil_file|0|0|2021.3.22|12:3:14 */
        info_ptr->name = array[0];
        info_ptr->start = atoi(array[1].data());
        info_ptr->end = atoi(array[2].data());
        info_ptr->data = array[3];
        info_ptr->time = array[4];
        /* 用start 作为key值进行排序,key值最小的最先出堆。原value部分保持不变，作为map的second部分. */
        file_map.emplace(info_ptr->start, info_ptr);
    }
    for (auto iter : old_id) { /* 删除原有按file_x排序的信息，然后再写入按start排序的信息 */
		ini_.DeleteKey(section, iter);
	}
    ini_.Save();
    /* 重新添加 key=value */
    int index = 0,start = 0,free_begin = 0;
    for (auto iter : file_map) {
        string skey = "file_";
        skey += std::to_string(index);
        shared_ptr<FileInfo> info = iter.second;
        if (start < info->start) {  /* file need move.!!!!!! */
            /* 将info->start位置的数据 搬移到 start的位置,相当于把当前存储的文件重排之后从0位置开始存储 */
			handle(start, info->start, info->end - info->start);
		}
        string new_value = info->name + "|" + to_string(start) + "|" + to_string(start + info->end - info->start) + "|" + info->data + "|" + info->time;
		start += (info->end - info->start);
        free_begin = start;
        ini_.SetStringValue(section, skey, new_value);
        index++;
        LOG_WARN("", "[%s]= %s \n", skey.data(), new_value.data());
    }
    string free_begin_str("free_begin");
	string free_space_str("free_space");
	string total_space_str("total_space");
	int total_space =0 ;
	ini_.GetIntValue(section, total_space_str, &total_space);

	ini_.SetIntValue(section, (string)("file_num"), index);
	ini_.SetIntValue(section, free_begin_str, free_begin);
	ini_.SetIntValue(section, free_space_str, total_space - free_begin);

	ini_.Save();
    return 0;
}
/* 重新创建一个ini文件，基本上复制了本ini的信息 */
int StorageInfo::CreatUploadIni(const char* file_path){
    remove(file_path);int ret = 0;
    utility::IniFile * upload_ini = new IniFile;
    upload_ini->Load((string)file_path);
    string mode = GetRecordMode();
	upload_ini->SetStringValue("SYSTEM","record_mode",mode);
    /* 注释部分是之前天5列表复制部分 */
    // int file_num = 0;
	// int ret = ini_.GetIntValue("FILE_LIST","file_num",&file_num);
	// if(ret){
	// 	LOG_FATAL("","get FILE_LIST file_num fail 0x%x", ret);
	// }
    // upload_ini->SetIntValue("FILE_LIST", "file_num", file_num);
    // if(file_num > 0){
	// 	IniSection *sec = ini_.getSection("FILE_LIST");
	// 	for(vector<IniItem>::iterator iter= sec->begin(); iter != sec->end(); ++iter){
	// 		upload_ini->SetStringValue("FILE_LIST", iter->key, iter->value);
	// 	}
	// }
    int channel_num = 0;
	ret = ini_.GetIntValue("SYSTEM","channel_num",&channel_num);
    upload_ini->SetIntValue("SYSTEM","channel_num",channel_num);
    for(int i = 0; i < channel_num; i++){
		string channel_str = "CHANNEL_" + to_string(i);
		int free_space = 0,file_num = 0,ret = OK;
		// ret = ini_.GetIntValue(channel_str,"total_space",&free_space);
		// upload_ini->SetIntValue(channel_str,"total_space",free_space);

		// ret = ini_.GetIntValue(channel_str,"free_space",&free_space);
		// upload_ini->SetIntValue(channel_str,"free_space",free_space);

        ret = ini_.GetIntValue(channel_str,"free_space",&file_num);
        // upload_ini->SetIntValue(channel_str,"file_num",file_num);
        if(file_num > 0){
            IniSection *sec = ini_.getSection(channel_str);
            for(vector<IniItem>::iterator iter= sec->begin(); iter != sec->end(); ++iter){
                upload_ini->SetStringValue(channel_str,iter->key,iter->value);
            }
        }
        upload_ini->DeleteKey(channel_str,"free_begin");
        upload_ini->DeleteKey(channel_str,"dirty_space");
	}

	upload_ini->Save();
	LOG_DEBUG("","upload.ini is ready");
	delete(upload_ini);
	return OK;
}
/* 打印某channel的信息，默认channel 0 */
void StorageInfo::DebugPrintInfo(int channel){
    auto print_kv = [this](int ch){
		string section("CHANNEL_");
		section += to_string(ch);
		int total;
		printf("[%s] \n", section.data());
		if(ini_.HasSection(section)){
			 IniSection *sec = ini_.getSection(section);
			 auto iter = sec->begin();
			 for(;iter != sec->end();iter++){
				 IniItem it = *iter;
				 printf("%s = %s \n",it.key.data(), it.value.data());
			 }
		}
	};
	if(channel > 0){
		int channel_nums = 0;

		ini_.GetIntValue("SYSTEM","channel_num",&channel_nums);
		if(channel_nums==0){
			LOG_ERROR("","INI FORMATE ERROR");
		}
		for(int i=0; i< channel_nums; i++){
			print_kv(i);
		}
	} else{
		print_kv(channel);
	}
}

} /*namespace xml*/