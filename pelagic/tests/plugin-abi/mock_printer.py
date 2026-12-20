# Impressora Flashforge falsa (so para testes): responde /detail e /control como a API LAN e registra o que o plugin envia.
import json, sys
from http.server import BaseHTTPRequestHandler, HTTPServer
DETAIL = {"pid":40,"nozzleCnt":1,"nozzleStyle":0,"measure":"220x220x220","nozzleModel":"0.4","firmwareVersion":"1.2.3","macAddr":"AA:BB:CC:DD:EE:FF","ipAddr":"127.0.0.1","name":"MockCreator","lidar":1,"camera":1,"moveCtrl":1,"extrudeCtrl":1,"capability":123456789012,"location":"lab","status":"printing","jobId":"A-jobId","jobID":"B-jobID","job_id":"C","message":"D-message","jobName":"E","printFileName":"cube.3mf","printFileThumbUrl":"http://x/t.png","printLayer":12,"targetPrintLayer":240,"printProgress":0.42,"rightTemp":211.5,"rightTargetTemp":215.0,"leftTemp":1.5,"leftTargetTemp":2.5,"platTemp":61.5,"platTargetTemp":65.0,"chamberTemp":33.25,"chamberTargetTemp":40.0,"fillAmount":15.0,"zAxisCompensation":0.12,"rightFilamentType":"PLA","leftFilamentType":"PETG","currentPrintSpeed":88.0,"printSpeedAdjust":110.0,"printDuration":600.0,"estimatedTime":3600.0,"estimatedRightLen":1000.0,"estimatedLeftLen":2.0,"estimatedRightWeight":3.0,"estimatedLeftWeight":4.0,"coolingFanSpeed":77.0,"coolingFanLeftSpeed":55.0,"chamberFanSpeed":33.0,"hasRightFilament":True,"hasLeftFilament":False,"hasMatlStation":True,"internalFanStatus":"open","externalFanStatus":"close","clearFanStatus":"open","doorStatus":"close","lightStatus":"open","autoShutdown":"close","autoShutdownTime":30.0,"tvoc":0.5,"remainingDiskSpace":12.5,"cumulativePrintTime":1234.0,"cumulativeFilament":5678.0,"cameraStreamUrl":"http://127.0.0.1:8080/?action=stream","polarRegisterCode":"PRC","flashRegisterCode":"FRC","errorCode":"E0",
 "matlStationInfo":{"slotCnt":4,"currentSlot":2,"currentLoadSlot":0,"stateAction":0,"stateStep":0,"slotInfos":[{"slotId":1,"hasFilament":True,"materialName":"PLA","materialColor":"#FF0000"},{"slotId":2,"hasFilament":True,"materialName":"PETG","materialColor":"#00FF00"},{"slotId":3,"hasFilament":False,"materialName":"","materialColor":""},{"slotId":4,"hasFilament":True,"materialName":"ABS","materialColor":"#0000FF"}]},
 "indepMatlInfo":{"stateAction":0,"stateStep":0,"materialName":"TPU","materialColor":"#123456"}}
class H(BaseHTTPRequestHandler):
    def do_POST(self):
        n=int(self.headers.get('Content-Length',0)); body=self.rfile.read(n).decode("latin1")
        hdrs={k:v for k,v in self.headers.items() if k.lower() not in ('host','accept','user-agent','connection','content-type','expect')}
        sys.stderr.write("%s %s %s\n"%(self.path,json.dumps(hdrs),body[:300].encode('unicode_escape').decode())); sys.stderr.flush()
        if self.path=='/detail': out={"code":0,"message":"Success","detail":DETAIL}
        else: out={"code":0,"message":"Success"}
        b=json.dumps(out).encode()
        self.send_response(200); self.send_header('Content-Type','application/json'); self.send_header('Content-Length',str(len(b))); self.end_headers(); self.wfile.write(b)
    def log_message(self,*a): pass
HTTPServer(('127.0.0.1',18898),H).serve_forever()
