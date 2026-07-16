#include <string>
#include <string.h>

using namespace std;


int StripSlash(const char * path, char * buffer){
	string s_path(path);
	std::size_t found = s_path.find_last_of("/");
	string tmp = s_path.substr(found+1);
	strcpy(buffer,tmp.data());
//	printf("%s\n",buffer);
	return 0;
}

unsigned long diff_timespec(struct timespec *end_tm, struct timespec *start_tm)
{
	struct timespec r;
	int i = 0;
	unsigned long ret = 0;

	r.tv_sec = end_tm->tv_sec - start_tm->tv_sec;
	if (end_tm->tv_nsec < start_tm->tv_nsec) {
		r.tv_nsec = end_tm->tv_nsec + 1000000000L - start_tm->tv_nsec;
		r.tv_sec--;
	} else {
		r.tv_nsec = end_tm->tv_nsec - start_tm->tv_nsec ;
	}

	ret = r.tv_nsec;
	for (i = 0; i < (int)(r.tv_sec); i++)
		ret += 1000000000L;
	
	return ret;
}
