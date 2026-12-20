#include <cstdio>
#include <dlfcn.h>
#include "slic3r/Utils/flashforge/FlashNetwork.h"
static int cb(long long n,long long t,void*){printf("progress %lld/%lld\n",n,t);return 0;}
int main(int argc,char**argv){
  void*h=dlopen(argv[1],RTLD_LAZY);
  auto init=(int(*)(const char*,const fnet_log_settings_t*))dlsym(h,"fnet_initlize");
  fnet_log_settings_t l{"/tmp/pelagic-abi-log",1,FNET_LOG_LEVEL_WARN};
  init(argv[2],&l);
  auto sg=(int(*)(const char*,unsigned short,const char*,const char*,const fnet_send_gcode_data_t*,int))dlsym(h,"fnet_lanDevSendGcode");
  fnet_material_mapping_t mm[2]={{0,2,"PLA","#FF0000","#00FF00"},{1,4,"PETG","#0000FF","#FFFFFF"}};
  fnet_send_gcode_data_t d{}; d.gcodeFilePath=argv[3]; d.thumbFilePath=""; d.gcodeDstName="dest name.3mf"; d.printNow=1; d.levelingBeforePrint=1; d.flowCalibration=0; d.firstLayerInspection=1; d.timeLapseVideo=0; d.useMatlStation=1; d.gcodeToolCnt=2; d.materialMappings=mm; d.callback=cb;
  printf("sendgcode rc=%d\n",sg("127.0.0.1",18898,"SN123","code123",&d,5000));
  auto sj=(int(*)(const char*,unsigned short,const char*,const char*,const fnet_local_job_data_t*,int))dlsym(h,"fnet_lanDevStartJob");
  fnet_local_job_data_t j{}; j.jobId=""; j.thumbUrl=""; j.fileName="stored.3mf"; j.printNow=1; j.levelingBeforePrint=1; j.flowCalibration=0; j.firstLayerInspection=0; j.timeLapseVideo=1; j.useMatlStation=1; j.gcodeToolCnt=2; j.materialMappings=mm;
  printf("startjob rc=%d\n",sj("127.0.0.1",18898,"SN123","code123",&j,5000));
  return 0;}
