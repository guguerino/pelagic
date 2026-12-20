#include <cstdio>
#include <dlfcn.h>
#include <malloc/malloc.h>
#include "slic3r/Utils/flashforge/FlashNetwork.h"
int main(int argc,char**argv){
  void*h=dlopen(argv[1],RTLD_LAZY); if(!h){printf("dlopen %s\n",dlerror());return 1;}
  auto init=(int(*)(const char*,const fnet_log_settings_t*))dlsym(h,"fnet_initlize");
  auto det=(int(*)(const char*,unsigned short,const char*,const char*,fnet_dev_detail_t**,int))dlsym(h,"fnet_getLanDevDetail");
  auto fre=(void(*)(const fnet_dev_detail_t*))dlsym(h,"fnet_freeDevDetail");
  fnet_log_settings_t l{"/tmp/pelagic-abi-log",1,FNET_LOG_LEVEL_WARN};
  printf("init=%d\n",init(argv[2],&l));
  fnet_dev_detail_t*d=nullptr; int r=det("127.0.0.1",18898,"SN123","code123",&d,5000);
  printf("detail rc=%d d=%p malloc_size=%zu sizeof=%zu\n",r,(void*)d,d?malloc_size(d):0,sizeof(*d));
  if(d){
   printf("pid=%d nozzleCnt=%d measure=%s fw=%s name=%s cap=%lld location=%s status=%s jobId=%s file=%s thumb=%s\n",d->pid,d->nozzleCnt,d->measure,d->firmwareVersion,d->name,d->capability,d->location,d->status,d->jobId,d->printFileName,d->printFileThumbUrl);
   printf("layer=%d/%d prog=%.2f right=%.2f/%.2f plat=%.2f/%.2f chamber=%.2f/%.2f fill=%.1f z=%.2f speed=%.1f adj=%.1f dur=%.1f est=%.1f\n",d->printLayer,d->targetPrintLayer,d->printProgress,d->rightTemp,d->rightTargetTemp,d->platTemp,d->platTargetTemp,d->chamberTemp,d->chamberTargetTemp,d->fillAmount,d->zAxisCompensation,d->currentPrintSpeed,d->printSpeedAdjust,d->printDuration,d->estimatedTime);
   printf("fans %.0f %.0f %.0f hasR=%d hasL=%d hasStation=%d\n",d->coolingFanSpeed,d->coolingFanLeftSpeed,d->chamberFanSpeed,d->hasRightFilament,d->hasLeftFilament,d->hasMatlStation);
   printf("station slots=%d cur=%d\n",d->matlStationInfo.slotCnt,d->matlStationInfo.currentSlot);
   for(int i=0;d->matlStationInfo.slotInfos&&i<d->matlStationInfo.slotCnt;i++) printf("  slot %d has=%d %s %s\n",d->matlStationInfo.slotInfos[i].slotId,d->matlStationInfo.slotInfos[i].hasFilament,d->matlStationInfo.slotInfos[i].materialName,d->matlStationInfo.slotInfos[i].materialColor);
   printf("indep %s %s\n",d->indepMatlInfo.materialName,d->indepMatlInfo.materialColor);
   printf("int=%s ext=%s clear=%s door=%s light=%s auto=%s autoT=%.0f tvoc=%.2f disk=%.1f cum=%.0f/%.0f cam=%s prc=%s frc=%s err=%s\n",d->internalFanStatus,d->externalFanStatus,d->clearFanStatus,d->doorStatus,d->lightStatus,d->autoShutdown,d->autoShutdownTime,d->tvoc,d->remainingDiskSpace,d->cumulativePrintTime,d->cumulativeFilament,d->cameraStreamUrl,d->polarRegisterCode,d->flashRegisterCode,d->errorCode);
   fre(d);
  }
  // control structs
  auto temp=(int(*)(const char*,unsigned short,const char*,const char*,const fnet_temp_ctrl_t*,int))dlsym(h,"fnet_ctrlLanDevTemp");
  fnet_temp_ctrl_t t{}; t.platformTemp=61;t.rightTemp=212;t.leftTemp=3;t.chamberTemp=44; printf("temp rc=%d\n",temp("127.0.0.1",18898,"SN123","code123",&t,5000));
  auto light=(int(*)(const char*,unsigned short,const char*,const char*,const fnet_light_ctrl_t*,int))dlsym(h,"fnet_ctrlLanDevLight");
  fnet_light_ctrl_t lc{"open"}; printf("light rc=%d\n",light("127.0.0.1",18898,"SN123","code123",&lc,5000));
  auto af=(int(*)(const char*,unsigned short,const char*,const char*,const fnet_air_filter_ctrl_t*,int))dlsym(h,"fnet_ctrlLanDevAirFilter");
  fnet_air_filter_ctrl_t a{"open","close"}; printf("air rc=%d\n",af("127.0.0.1",18898,"SN123","code123",&a,5000));
  auto cf=(int(*)(const char*,unsigned short,const char*,const char*,const fnet_clear_fan_ctrl_t*,int))dlsym(h,"fnet_ctrlLanDevClearFan");
  fnet_clear_fan_ctrl_t c{"open"}; printf("clearfan rc=%d\n",cf("127.0.0.1",18898,"SN123","code123",&c,5000));
  auto mv=(int(*)(const char*,unsigned short,const char*,const char*,const fnet_move_ctrl_t*,int))dlsym(h,"fnet_ctrlLanDevMove");
  fnet_move_ctrl_t m{"z",-5.5}; printf("move rc=%d\n",mv("127.0.0.1",18898,"SN123","code123",&m,5000));
  auto ex=(int(*)(const char*,unsigned short,const char*,const char*,const fnet_extrude_ctrl_t*,int))dlsym(h,"fnet_ctrlLanDevExtrude");
  fnet_extrude_ctrl_t e{"e",12.5}; printf("extrude rc=%d\n",ex("127.0.0.1",18898,"SN123","code123",&e,5000));
  auto hm=(int(*)(const char*,unsigned short,const char*,const char*,int))dlsym(h,"fnet_ctrlLanDevHoming");
  printf("home rc=%d\n",hm("127.0.0.1",18898,"SN123","code123",5000));
  auto pr=(int(*)(const char*,unsigned short,const char*,const char*,const fnet_print_ctrl_t*,int))dlsym(h,"fnet_ctrlLanDevPrint");
  fnet_print_ctrl_t p{0.07,125,71,52,33}; printf("print rc=%d\n",pr("127.0.0.1",18898,"SN123","code123",&p,5000));
  auto jb=(int(*)(const char*,unsigned short,const char*,const char*,const fnet_job_ctrl_t*,int))dlsym(h,"fnet_ctrlLanDevJob");
  fnet_job_ctrl_t j{"job-42","pause"}; printf("job rc=%d\n",jb("127.0.0.1",18898,"SN123","code123",&j,5000));
  auto st=(int(*)(const char*,unsigned short,const char*,const char*,const fnet_state_ctrl_t*,int))dlsym(h,"fnet_ctrlLanDevState");
  fnet_state_ctrl_t s{"setClearPlatform"}; printf("state rc=%d\n",st("127.0.0.1",18898,"SN123","code123",&s,5000));
  auto ec=(int(*)(const char*,unsigned short,const char*,const char*,const fnet_error_code_ctrl_t*,int))dlsym(h,"fnet_ctrlLanDevErrorCode");
  fnet_error_code_ctrl_t er{"clearErrorCode","E0"}; printf("err rc=%d\n",ec("127.0.0.1",18898,"SN123","code123",&er,5000));
  auto ms=(int(*)(const char*,unsigned short,const char*,const char*,const fnet_matl_station_ctrl_t*,int))dlsym(h,"fnet_ctrlLanDevMatlStation");
  fnet_matl_station_ctrl_t mc{3,1}; printf("matl rc=%d\n",ms("127.0.0.1",18898,"SN123","code123",&mc,5000));
  auto im=(int(*)(const char*,unsigned short,const char*,const char*,const fnet_indep_matl_ctrl_t*,int))dlsym(h,"fnet_ctrlLanDevIndepMatl");
  fnet_indep_matl_ctrl_t ic{1}; printf("indep rc=%d\n",im("127.0.0.1",18898,"SN123","code123",&ic,5000));
  auto cm=(int(*)(const char*,unsigned short,const char*,const char*,const fnet_matl_station_config_t*,int))dlsym(h,"fnet_configLanDevMatlStation");
  fnet_matl_station_config_t cc{2,"PETG","#00FF00"}; printf("cfgmatl rc=%d\n",cm("127.0.0.1",18898,"SN123","code123",&cc,5000));
  auto ci=(int(*)(const char*,unsigned short,const char*,const char*,const fnet_indep_matl_config_t*,int))dlsym(h,"fnet_configLanDevIndepMatl");
  fnet_indep_matl_config_t cn{"TPU","#123456"}; printf("cfgindep rc=%d\n",ci("127.0.0.1",18898,"SN123","code123",&cn,5000));
  auto pd=(int(*)(const char*,unsigned short,const char*,const char*,const fnet_plate_detect_ctrl_t*,int))dlsym(h,"fnet_ctrlLanDevPlateDetect");
  fnet_plate_detect_ctrl_t pdc{"continue"}; printf("plate rc=%d\n",pd("127.0.0.1",18898,"SN123","code123",&pdc,5000));
  return 0; }
