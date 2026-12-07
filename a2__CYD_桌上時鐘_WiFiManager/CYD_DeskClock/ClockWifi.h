#pragma once
// One worker owns the config portal. The Arduino loop remains free to update the TFT and timers.
#include <WiFi.h>
#include <WiFiManager.h>
#include <esp_random.h>
#include <freertos/FreeRTOS.h>
#include <freertos/task.h>
#include <cstdio>
#include <cstring>

class ClockWifi {
public:
  enum Stage : uint8_t { Trying, Offline, Connected, Portal, PortalEnded, WorkerError };
  struct View { Stage stage; char ip[16]; char key[9]; };
private:
  portMUX_TYPE mux=portMUX_INITIALIZER_UNLOCKED;
  View view{Trying, "", ""};
  bool pending=false, initialized=false, triedBoot=false, ended=false;
  uint32_t since=0;
  char ssid[24]{};
  static constexpr uint32_t BOOT_TRY_MS=12000;

  void publish(Stage stage, const char* ip=""){
    View next{stage, "", ""};
    snprintf(next.ip,sizeof next.ip,"%s",ip);
    portENTER_CRITICAL(&mux);
    view=next;
    portEXIT_CRITICAL(&mux);
  }
  bool consume(){
    portENTER_CRITICAL(&mux);
    const bool result=pending;
    pending=false;
    portEXIT_CRITICAL(&mux);
    return result;
  }
  void startPortal(){
    // Display these details from the main loop, never write the TFT from this task.
    char key[9];
    snprintf(key,sizeof key,"%08lu",(unsigned long)(esp_random()%100000000UL));
    portENTER_CRITICAL(&mux);
    memcpy(view.key,key,sizeof view.key);
    view.stage=Portal;
    view.ip[0]='\0';
    pending=false; // Coalesce any duplicate taps while this worker was starting.
    portEXIT_CRITICAL(&mux);
    WiFi.setAutoReconnect(false);
    {
      WiFiManager wm;
      wm.setDebugOutput(false);
      wm.setConnectTimeout(12);
      wm.setSaveConnectTimeout(12);
      wm.setConfigPortalTimeout(180);
      wm.setConfigPortalBlocking(false);
      wm.startConfigPortal(ssid,key);
      while(wm.getConfigPortalActive()){
        // Saving can wait on the router inside process(); not on the TFT task.
        wm.process();
        vTaskDelay(pdMS_TO_TICKS(15));
      }
    }
    WiFi.setAutoReconnect(true);
    ended=WiFi.status()!=WL_CONNECTED;
    if(ended)publish(PortalEnded);
    else publish(Connected,WiFi.localIP().toString().c_str());
  }
  static void worker(void* arg){
    auto& self=*static_cast<ClockWifi*>(arg);
    for(;;){self.service();vTaskDelay(pdMS_TO_TICKS(100));}
  }
public:
  void begin(){
    snprintf(ssid,sizeof ssid,"CYD-Clock-%06lX",(unsigned long)(ESP.getEfuseMac()&0xFFFFFFULL));
    if(xTaskCreate(worker,"clockWifi",8192,this,1,nullptr)!=pdPASS)publish(WorkerError);
  }
  bool request(){
    portENTER_CRITICAL(&mux);
    const bool allowed=!pending && view.stage!=Portal && view.stage!=WorkerError;
    if(allowed)pending=true;
    portEXIT_CRITICAL(&mux);
    return allowed;
  }
  View snapshot(){
    portENTER_CRITICAL(&mux);
    View copy=view;
    portEXIT_CRITICAL(&mux);
    return copy;
  }
  const char* apName() const { return ssid; }
  void service(){
    if(!initialized){
      initialized=true;
      WiFi.mode(WIFI_STA);WiFi.setAutoReconnect(true);
      WiFi.begin(); // Saved credentials only; no SSID/password in the sketch.
      since=millis();
    }
    bool up=WiFi.status()==WL_CONNECTED;
    if(consume() || (!triedBoot && !up && millis()-since>=BOOT_TRY_MS)){
      triedBoot=true;
      startPortal();
    }else if(up){
      triedBoot=true;
      ended=false;
      publish(Connected,WiFi.localIP().toString().c_str());
    }else if(triedBoot){
      publish(ended?PortalEnded:Offline);
    }
  }
};
