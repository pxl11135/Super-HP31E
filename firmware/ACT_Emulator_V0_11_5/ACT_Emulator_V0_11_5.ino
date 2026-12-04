// ACT diagnostic console, GPL-2.0-only. See COPYING and README.
#include <Arduino.h>
#include <LittleFS.h>
#include "tusb.h"
#include <ctype.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "act_core.h"
#include "hardware/gpio.h"
#include "hardware/clocks.h"
#include "hardware/xosc.h"
#include "hardware/pll.h"
#include "hardware/sync.h"
#include "hardware/regs/clocks.h"
#include "pico/time.h"
#include "pico/mutex.h"
static uint32_t ledOnUs = 500, ledFrameUs = 6500, ledMaxOn = 10; // protected by ledMutex
constexpr uint8_t DIGITS = 10;
constexpr bool REVERSE = false;
constexpr uint8_t SIGN_PIN = 22; // GP22, physical pin 29, A- via 470 ohm
static bool pendingSign=false; // protected by ledMutex
constexpr uint32_t SEG_MASK = 0x1FFu; // GP0..8; GP9 spare
constexpr uint32_t COM_MASK = 0xFFC00u; // GP10..19
const uint16_t NUM[] = {0x3F,0x06,0x5B,0x4F,0x66,0x6D,0x7D,0x07,0x7F,0x6F};
uint16_t buf[DIGITS] = {};
static mutex_t ledMutex;
static uint16_t pending[DIGITS] = {};
static bool lowScan=false; // atomic, core 0 publishes
static bool clockPause=false, clockPaused=false;
static bool deepPark=false;
static uint32_t awakeHz=0;
void allOff() {
  gpio_set_dir_in_masked(COM_MASK);
  gpio_clr_mask(SEG_MASK | (1u << SIGN_PIN));
}

void lightGroup(uint8_t digit, uint32_t mask, uint32_t onUs) {
  allOff();
  gpio_set_mask(mask);
  gpio_set_dir(10 + digit, GPIO_OUT);
  delayMicroseconds(onUs);
  allOff();
}

// Scan with all anodes LOW and only one cathode driven LOW.
// Other cathodes are high impedance, preventing output contention.
// V0.11.5: K1..K7 x KR1..KR5, as wired in the PDF.
constexpr uint8_t KEY_ROWS=7, KEY_COLS=5;
constexpr uint8_t COL_PINS[KEY_COLS]={20,21,26,27,28};
constexpr uint32_t KEY_ROW_MASK=0x1FC00u;
// Physical positions, bottom row first. HP31E names from existing ROM key table.
static const char *const KEY_NAMES[KEY_ROWS][KEY_COLS]={
 {nullptr,"/","0",".","%"},
 {nullptr,"*","1","2","3"},
 {nullptr,"+","4","5","6"},
 {nullptr,"-","7","8","9"},
 {nullptr,"enter","chs","eex","clx"},
 {"swap","rdn","sto","rcl","f"},
 {"sqrt","1/x","pow","exp","ln"}
};
constexpr uint8_t keyId(unsigned row,unsigned col){return row*KEY_COLS+col+1;}
static uint8_t keyEvent=0;
static uint64_t stableKey=0,candidateKey=0;
static uint32_t candidateSince=0;
static bool keyArmed=false;
static bool keyMatrixTest=false;
static bool columnsReleased(){for(auto p:COL_PINS)if(!gpio_get(p))return false;return true;}
static bool bootHeld(unsigned row,unsigned col){
  allOff();gpio_put(10+row,0);gpio_set_dir(10+row,GPIO_OUT);
  delayMicroseconds(100);bool held=true;
  for(unsigned i=0;i<10;++i){if(gpio_get(COL_PINS[col]))held=false;sleep_ms(2);}
  allOff();return held;
}
static uint8_t menuEvent(uint8_t k){
  switch(k){case keyId(1,3):return 1;case keyId(4,1):return 2;
  case keyId(2,1):return 3;case keyId(4,4):return 4;default:return 0;}
}
static void scanKeys(){
  uint64_t bits=0;allOff();
  for(uint8_t row=0;row<KEY_ROWS;++row){
    gpio_put(10+row,0);gpio_set_dir(10+row,GPIO_OUT);delayMicroseconds(30);
    for(uint8_t col=0;col<KEY_COLS;++col)
      if(!gpio_get(COL_PINS[col]))bits|=uint64_t(1)<<(row*KEY_COLS+col);
    gpio_set_dir(10+row,GPIO_IN);
  }
  uint32_t now=millis();
  if(bits!=candidateKey){candidateKey=bits;candidateSince=now;}
  if((uint32_t)(now-candidateSince)<20)return;
  if(!bits){stableKey=0;keyArmed=true;return;}
  if(bits==stableKey)return;
  stableKey=bits;if(!keyArmed)return;keyArmed=false;
  if(bits&(bits-1))return;
  uint8_t event=1;while(!(bits&1)){bits>>=1;++event;}
  uint8_t empty=0;
  __atomic_compare_exchange_n(&keyEvent,&empty,event,false,__ATOMIC_RELEASE,__ATOMIC_RELAXED);
}

void refreshDisplay() {
  uint32_t start = micros();
  scanKeys();
  mutex_enter_blocking(&ledMutex);
  memcpy(buf,pending,sizeof(buf));
  const bool signOn=pendingSign;
  const uint32_t onUs=ledOnUs, frameUs=ledFrameUs, maxOn=ledMaxOn;
  mutex_exit(&ledMutex);
  for (uint8_t i = 0; i < DIGITS; ++i) {
    uint8_t digit = REVERSE ? DIGITS - 1 - i : i;
    uint32_t mask = 0;
    uint8_t count = 0;
    for (uint8_t s = 0; s < 9; ++s) {
      if (buf[i] & (1u << s)) {
        mask |= 1u << s;
        if (++count == maxOn) {
          lightGroup(digit, mask, onUs);
          mask = 0;
          count = 0;
        }
      }
    }
    if (count) lightGroup(digit, mask, onUs);
  }
  allOff();
  // Dedicated sign gets one normal segment pulse per frame, with cathodes off.
  if(signOn){gpio_put(SIGN_PIN,1);delayMicroseconds(onUs*2);gpio_put(SIGN_PIN,0);}
  while ((uint32_t)(micros() - start) < frameUs) {
    delayMicroseconds(1);
  }
}


// Core 1 exclusively owns the LED GPIOs. Core 0 publishes complete frames.
static volatile bool ledReady=false;
static bool safeBootKey=false, menuBootKey=false, gameBootKey=false;
void setup1(){
  mutex_init(&ledMutex);
  gpio_init(SIGN_PIN);gpio_disable_pulls(SIGN_PIN);gpio_put(SIGN_PIN,0);
  gpio_set_drive_strength(SIGN_PIN,GPIO_DRIVE_STRENGTH_4MA);gpio_set_dir(SIGN_PIN,GPIO_OUT);
  for (uint8_t p = 0; p < 20; ++p) {
    gpio_init(p);
    gpio_disable_pulls(p);
    gpio_put(p, 0);
    gpio_set_drive_strength(p, p < 10 ? GPIO_DRIVE_STRENGTH_4MA : GPIO_DRIVE_STRENGTH_12MA);
    gpio_set_dir(p, p < 9 ? GPIO_OUT : GPIO_IN);
  }
  for(auto p:COL_PINS){gpio_init(p);gpio_set_dir(p,GPIO_IN);gpio_pull_up(p);}
  safeBootKey=bootHeld(4,4);
  menuBootKey=bootHeld(4,1);
  gameBootKey=bootHeld(2,1);
  candidateSince=millis();
  allOff();
  __atomic_store_n(&ledReady,true,__ATOMIC_RELEASE);
}
void loop1(){
  if(__atomic_load_n(&clockPause,__ATOMIC_ACQUIRE)){
    allOff();
    bool deep=__atomic_load_n(&deepPark,__ATOMIC_ACQUIRE);
    uint32_t irq=0;
    if(deep) irq=save_and_disable_interrupts();
    __atomic_store_n(&clockPaused,true,__ATOMIC_RELEASE);
    while(__atomic_load_n(&clockPause,__ATOMIC_ACQUIRE)) tight_loop_contents();
    if(deep){
      // Wake key is consumed; require a debounced release before next key.
      stableKey=0; candidateKey=0; candidateSince=millis(); keyArmed=false;
      restore_interrupts(irq);
    }
    __atomic_store_n(&clockPaused,false,__ATOMIC_RELEASE);
  }
  if(__atomic_load_n(&lowScan,__ATOMIC_ACQUIRE)){
    scanKeys();sleep_ms(10);
  }else refreshDisplay();
}
static char displayChar(unsigned a,unsigned b){
  const char *chars="0123456789rHoPE ";
  return b==6?(a==9?'-':' '):chars[a&15];
}
static uint16_t glyph(char c){
  if(c>='0'&&c<='9')return NUM[c-'0'];
  switch(c){case '-':return 0x40;case 'r':return 0x50;case 'H':return 0x76;case 'o':return 0x5c;case 'P':return 0x73;case 'E':return 0x79;default:return 0;}
}
// V0.11: fixed ten-cell display, preserving punctuation.
// V0.11: APO enters DORMANT directly; ACT RAM retained.
static bool apoEnabled=true, sleeping=false;
static uint32_t apoSeconds=10, lastActivity=0;
static bool menuActive=false, gameActive=false;
static void updateLED(){
  if(menuActive || gameActive)return;
  if(!__atomic_load_n(&ledReady,__ATOMIC_ACQUIRE))return;
  if(sleeping){
    mutex_enter_blocking(&ledMutex);memset(pending,0,sizeof(pending));pendingSign=false;mutex_exit(&ledMutex);
    return;
  }
  uint16_t cells[12]={}; unsigned pos=0, used=0; bool sign=false;
  if(fault<0 && (act_reg->flags&F_DISPLAY_ON)){
    sign=(act_reg->b[12]&4)||(act_reg->b[12]==2&&act_reg->a[12]==8);
    for(int i=12;i>=3;--i){
      unsigned b=act_reg->b[i],a=act_reg->a[i]&15;
      uint16_t m=glyph(displayChar(a,b));
      if(b!=6){if((b&3)==3)m|=0x100;else if(b&3)m|=0x80;}
      cells[pos++]=m;
    }
    used=pos;
    while(used && !cells[used-1])--used;
  }
  // Mantissa sign uses A-; all ten numeric cells retain their positions.
  uint16_t next[DIGITS]={};
  for(unsigned i=0;i<DIGITS && i<used;++i) next[i]=cells[i];
  mutex_enter_blocking(&ledMutex);memcpy(pending,next,sizeof(next));pendingSign=sign;mutex_exit(&ledMutex);
}

static char line[100]; static unsigned len=0; static bool trace=false, overflow=false;
// USB is detached before dormant and reattached after clock restoration.
static bool consoleEnabled=true;
static bool usbRecovered=false;
static bool consoleReady(){return consoleEnabled && (!usbRecovered || (tud_mounted() && tud_cdc_connected()));}
struct ConsoleGate {
  template<class... A> void printf(const char *fmt,A... a){if(consoleReady()) Serial.printf(fmt,a...);}
  void print(const char *s){if(consoleReady()) Serial.print(s);}
  void write(uint8_t c){if(consoleReady()) Serial.write(c);}
  int available(){return consoleReady() ? Serial.available() : 0;}
  int read(){return consoleReady() ? Serial.read() : -1;}
  void flush(){if(consoleReady()) Serial.flush();}
  void begin(unsigned long baud){Serial.begin(baud);}
};
static ConsoleGate console;
static void out(const char *s){console.print(s);}
static void resetCPU(){memset(act_reg,0,sizeof(*act_reg)); woodstock_reset(); act_reg->s=0; fault=-1; cycles=0; crc=0; last_opcode=0;}
static void showReg(const char *name,const uint8_t *r,bool packed=false){char b[32]; unsigned n=0; for(int i=13;i>=0;i--){unsigned d=packed?((r[i/2]>>((i%2)*4))&15):r[i]; b[n++]="0123456789ABCDEF"[d&15];} b[n]=0; console.printf("%s = %s\r\n",name,b);}
static void status(){console.printf("PC=%04o BANK=%u P=%u F=%X S=%04X BASE=%u CARRY=%u PREV=%u STATE=%u SP=%d RAM=%d CYCLES=%lu FAULT=%d\r\n",act_reg->pc,!!(act_reg->flags&F_BANK),act_reg->p,act_reg->f,act_reg->s,arithmetic_base(act_reg),!!(act_reg->flags&F_CARRY),!!(act_reg->flags&F_PREV_CARRY),act_reg->inst_state,act_reg->sp,act_reg->ram_addr,(unsigned long)cycles,fault);}
static void regs(){showReg("A",act_reg->a);showReg("B",act_reg->b);showReg("C",act_reg->c);showReg("Y",act_reg->y,true);showReg("Z",act_reg->z,true);showReg("T",act_reg->t,true);showReg("M1",act_reg->m1,true);showReg("M2",act_reg->m2,true);status();}
// V0.7: observe actual executed instructions, not branch operands.
static bool debugEnabled=false;
static bool keyTraceEnabled=true, keyTraceActive=false;
static uint32_t ktStart=0;
struct KeyTraceRow { uint32_t word; uint16_t pc, op, next; uint8_t bank, before, after, state, kind; };
static KeyTraceRow ktRows[96];
static unsigned ktUsed=0, ktDropped=0, ktCounts[6]={};
static uint32_t ktFirst[6]={};
static const char *ktNames[]={"STEP","S15-TEST1","S15-TEST0","S15-CLEAR","KEYS->A","KEYS->ROM"};
static void ktBegin(){keyTraceActive=debugEnabled && keyTraceEnabled; if(!keyTraceActive)return; ktStart=cycles;ktUsed=ktDropped=0;memset(ktCounts,0,sizeof(ktCounts));memset(ktFirst,0,sizeof(ktFirst));}
static void ktRecord(uint16_t pc,uint8_t bank,uint8_t state,uint8_t before){
  uint8_t after=!!(act_reg->s & (1u<<15));
  uint32_t word=cycles-ktStart; unsigned kind=0;
  if(state==norm){switch(last_opcode){case 01724:kind=1;break;case 01734:kind=2;break;case 01714:kind=3;break;case 00120:kind=4;break;case 00020:kind=5;break;}}
  if(kind){if(!ktCounts[kind]++)ktFirst[kind]=word;}
  // Keep early execution and relevant events; repeated polling is summarized.
  if(word>24 && (act_reg->flags&F_KEY) && (kind==1 || kind==3) && ktCounts[kind]>4)return;
  if(word>24 && before==after && (!kind || ktCounts[kind]>4))return;
  if(ktUsed>=96){++ktDropped;return;}
  ktRows[ktUsed++]={word,pc,last_opcode,act_reg->pc,bank,before,after,state,(uint8_t)kind};
}
static void ktPrint(unsigned long held){
  if(!keyTraceActive)return;
  keyTraceActive=false;
  out("[KEY TRACE] word phase bank PC opcode next S15 event\r\n");
  for(unsigned i=0;i<ktUsed;i++){const auto &r=ktRows[i];console.printf("%lu %s B%u %04o %04o %04o %u>%u %s state=%u\r\n",(unsigned long)r.word,r.word<=held?"DOWN":"UP",r.bank,r.pc,r.op,r.next,r.before,r.after,ktNames[r.kind],r.state);}
  for(unsigned i=1;i<6;i++){console.printf("[KEY EVENT] %s count=%u first=%lu\r\n",ktNames[i],ktCounts[i],(unsigned long)ktFirst[i]);}
  console.printf("[KEY TRACE END] release_after=%lu dropped=%u (first=0 means not seen)\r\n",held,ktDropped);
}
// Nominal vintage timing: 56 bit clocks per ACT word, adjustable word rate.
static bool originalSpeed=true;
static unsigned wordRate=3214;
static bool tick(){
  const bool displayWasOn = (act_reg->flags & F_DISPLAY_ON) != 0;
  const uint32_t wordStart=originalSpeed?micros():0;
  if(fault>=0)return false;
  if(keyTraceActive){
    uint16_t pc=act_reg->pc;
    uint8_t bank=!!(act_reg->flags&F_BANK), state=act_reg->inst_state, before=!!(act_reg->s&(1u<<15));
    woodstock_execute_cycle();
    ktRecord(pc,bank,state,before);
  }else woodstock_execute_cycle();
  // V0.11.1: publish ROM display transitions during execution, not only at idle.
  if (displayWasOn != ((act_reg->flags & F_DISPLAY_ON) != 0) || fault >= 0)
    updateLED();
  if((debugEnabled && trace)||fault>=0)console.printf("%04o : %04o -> %04o carry=%u fault=%d\r\n",act_reg->prev_pc,last_opcode,act_reg->pc,!!(act_reg->flags&F_CARRY),fault);
  if(originalSpeed){
    const uint32_t period=(1000000u+wordRate/2)/wordRate;
    const uint32_t elapsed=micros()-wordStart;
    if(elapsed<period) delayMicroseconds(period-elapsed);
  }
  return fault<0;
}
static unsigned ar(unsigned op,unsigned field=6){return (op<<5)|(field<<2)|2;}
static unsigned tests(){unsigned fail=0; resetCPU(); act_reg->a[0]=9;act_reg->b[0]=1;program[0]=ar(9);tick(); if(act_reg->a[0]!=0||act_reg->a[1]!=1)fail++; resetCPU();act_reg->a[1]=1;act_reg->b[0]=1;program[0]=ar(16);tick();if(act_reg->a[0]!=9||act_reg->a[1]!=0)fail++;resetCPU();act_reg->flags &= ~F_DECIMAL;act_reg->a[0]=15;act_reg->b[0]=1;program[0]=ar(9);tick();if(act_reg->a[0]!=0||act_reg->a[1]!=1)fail++;resetCPU();program[0]=(4<<2)|1;program[4]=01020;tick();if(act_reg->pc!=4)fail++;tick();if(act_reg->pc!=1)fail++;resetCPU();program[0]=ar(23);program[1]=7;tick();tick();if(act_reg->pc!=7)fail++;resetCPU();program[0]=(7<<6)|030;tick();if(act_reg->c[0]!=7||act_reg->p!=13)fail++;resetCPU();act_reg->c[0]=5;program[0]=ar(15);tick();if(act_reg->c[0]!=6)fail++;resetCPU();return fail;}
static void display(){
 const char *chars="0123456789rHoPE ";
 out("DISPLAY: ["); if(act_reg->flags&F_DISPLAY_ON){int left=12,right=3; if((act_reg->b[left]&4)||(act_reg->b[left]==2&&act_reg->a[left]==8))out("-");for(int i=left;i>=right;i--){unsigned a=act_reg->a[i]&15,b=act_reg->b[i];console.write(b==6?(a==9?'-':' '):chars[a]);if(b!=6&&(b&3))out((b&3)==3?",":".");}}else out("off");out("]\r\n");}
static void runWords(unsigned n){while(n--&&tick()){} }
static bool fsOK=false;
static unsigned romCRC(unsigned start){unsigned c=1023;for(unsigned i=start;i<start+1024;i++){unsigned w=program[i];for(int j=0;j<10;j++,w>>=1){unsigned b=c&1;c>>=1;if(b^(w&1))c^=0x331;}}return c;}
static bool validROM(){return romCRC(0)==0x78 && romCRC(1024)==0x78;}
static bool restoreROM(){if(!fsOK)return false;File f=LittleFS.open("/hp31e.rom","r");if(!f)return false;bool ok=f.size()==4096 && f.read((uint8_t*)program,4096)==4096;f.close();return ok&&validROM();}
static void saveROM(){if(!fsOK||!validROM()){out("SAVE FAILED: FS unavailable or CRC invalid\r\n");return;}File f=LittleFS.open("/hp31e.tmp","w");if(!f){out("SAVE FAILED\r\n");return;}bool ok=f.write((const uint8_t*)program,4096)==4096;f.close();if(ok)ok=LittleFS.rename("/hp31e.tmp","/hp31e.rom");out(ok?"ROM SAVED\r\n":"SAVE FAILED\r\n");}
// HP-31E ROM bank 0: observed idle loop 03203 <-> 03204 (octal).
// ACK mode releases on dispatch or verified ROM release-wait entry.
enum KeyExecMode { EXEC_FIXED, EXEC_AUTO, EXEC_ACK };
static KeyExecMode keyExecMode=EXEC_ACK;
static bool keyHandshakeBlocked=false;
static int idlePhase(){
  if(act_reg->flags & F_BANK) return -1;
  if(act_reg->pc==03203 && act_reg->inst_state==0) return 0;
  if(act_reg->pc==03204 && act_reg->inst_state==1) return 1;
  return -1;
}
static bool runToIdle(unsigned limit){
  int prev=idlePhase(); unsigned alternating=0;
  while(limit--){
    if(!tick()) return false;
    int now=idlePhase();
    if(now>=0 && prev>=0 && now!=prev) ++alternating;
    else alternating=0;
    prev=now;
    if(alternating>=8) return true;
  }
  return false;
}
// ACK is generated only after the actual HP-31E dispatch instruction executes.
static bool pressKey(unsigned code){
  if(keyExecMode==EXEC_ACK && (keyHandshakeBlocked || fault>=0 || idlePhase()<0 ||
      (act_reg->flags&F_KEY) || (act_reg->s&(1u<<15)) || !code || code>255)){
    out("[ACK] NOT READY; inspect status or boot ROM\r\n"); status(); return false;
  }
  unsigned long start=cycles, t=micros();
  ktBegin();
  act_reg->key_buf=code; act_reg->flags|=F_KEY;
  bool ack=false, idle=false, releaseAck=false;
  if(keyExecMode==EXEC_ACK){
    for(unsigned n=0;n<30000;n++){
      const bool dispatch=!(act_reg->flags&F_BANK) && act_reg->pc==03446 &&
        act_reg->inst_state==norm && program[03446]==00020 &&
        (act_reg->flags&F_KEY) && act_reg->key_buf==code;
      const bool releaseWait=!(act_reg->flags&F_BANK) && act_reg->pc==03200 &&
        act_reg->inst_state==norm && program[03200]==01714 &&
        (act_reg->flags&F_KEY);
      if(!tick()) break;
      if(releaseWait && !(act_reg->flags&F_BANK) && act_reg->pc==03201 &&
         !(act_reg->s&(1u<<15))){ack=true;releaseAck=true;break;}
      if(dispatch && !(act_reg->flags&F_BANK) && act_reg->pc==03400+code){ack=true;break;}
    }
  }else runWords(500);
  unsigned long held=cycles-start;
  woodstock_release_key();
  if(keyExecMode==EXEC_ACK && !ack){keyHandshakeBlocked=true; if(fault<0) idle=runToIdle(30000); }
  else if(keyExecMode!=EXEC_FIXED) idle=runToIdle(30000);
  else runWords(30000);
  unsigned long elapsed=micros()-t, total=cycles-start;
  const char *exitReason=fault>=0?"FAULT":(keyExecMode==EXEC_ACK&&!ack?"ACK_TIMEOUT":(keyExecMode==EXEC_FIXED?"FIXED":(idle?"IDLE":"LIMIT")));
  if(keyExecMode==EXEC_ACK && !idle) keyHandshakeBlocked=true;
  const bool failed=fault>=0 || (keyExecMode!=EXEC_FIXED && !idle) || (keyExecMode==EXEC_ACK && !ack);
  if(debugEnabled || failed){
  if(keyExecMode==EXEC_ACK){
    if(releaseAck) out("[ACK SOURCE] RELEASE_WAIT 3200\r\n");
    console.printf("[ACK] KEY=%04o ACCEPT=%s WORD=%lu READY=%s\r\n",code,ack?"YES":"NO",ack?held:0UL,idle?"YES":"NO");
  }
  console.printf("[PERF] KEY=%04o HOLD=%lu RELEASE=%lu TOTAL=%lu TIME=%lu us EXIT=%s\r\n",
    code,held,total-held,total,elapsed,exitReason);
  }
  ktPrint(held);
  if(failed && !debugEnabled)status();
  if(keyExecMode!=EXEC_FIXED && !idle && fault<0) out("WARNING: handshake incomplete; inspect status or boot ROM.\r\n");
  return fault<0 && (keyExecMode==EXEC_FIXED || (idle && (keyExecMode!=EXEC_ACK || ack)));
}
static void bootROM(){if(!validROM()){out("ROM CRC invalid; load first\r\n");return;}resetCPU();keyHandshakeBlocked=false;bool savedSpeed=originalSpeed;originalSpeed=false;runWords(30000);originalSpeed=savedSpeed;out("ROM CRC : PASS\r\n");out(fault<0 && idlePhase()>=0 && !(act_reg->s&(1u<<15)) && !(act_reg->flags&F_KEY)?"ACT     : READY\r\n":"ACT     : NOT READY\r\n");display();if(debugEnabled || fault>=0 || idlePhase()<0 || (act_reg->s&(1u<<15)) || (act_reg->flags&F_KEY))status();}

static bool calcKey(const char *s){const char *names[]={"0","1","2","3","4","5","6","7","8","9","enter","+","-","*","/",".","sqrt","chs","clx","f","1/x","ln","exp","pow","%","sto","rcl","swap","rdn","eex"};const unsigned codes[]={0102,0322,0321,0320,0142,0141,0140,0242,0241,0240,0163,0143,0243,0323,0103,0101,0064,0162,0160,0220,0063,0060,0061,0062,0100,0222,0221,0224,0223,0161};for(unsigned i=0;i<sizeof(codes)/sizeof(codes[0]);i++)if(!strcmp(s,names[i])){pressKey(codes[i]);display();if(debugEnabled)status();return true;}
 const char *shifted[]={"fix","sci","pi","10^x","log","deg","rad","grd","lastx","mant","clearall","clearreg","clearstk","rect","sin","cos","tan","polar","asin","acos","atan","todeg","toin","tofahrenheit","tolbm","torad","tomm","tocelsius","tokg"};
 const unsigned sc[]={0064,0063,0062,0061,0060,0224,0223,0222,0221,0163,0162,0161,0160,0243,0242,0241,0240,0143,0142,0141,0140,0323,0322,0321,0320,0103,0102,0101,0100};
 for(unsigned i=0;i<sizeof(sc)/sizeof(sc[0]);i++)if(!strcmp(s,shifted[i])){if(pressKey(0220))pressKey(sc[i]);display();if(debugEnabled)status();return true;}return false;}
static unsigned romCount=0; static bool loading=false;
static void wakeDisplay(){
  sleeping=false;__atomic_store_n(&lowScan,false,__ATOMIC_RELEASE);
  lastActivity=millis();updateLED();
}
// Shared manual and automatic RP2040 dormant path. USB cannot wake it.
static void deepSleep(){
#if defined(PICO_RP2040) && PICO_RP2040
  if(loading || fault>=0 || idlePhase()<0 || (act_reg->flags&F_KEY) || (act_reg->s&(1u<<15))){out("DEEP: ACT not idle\r\n");return;}
  wakeDisplay();
  if(sleeping || clock_get_hz(clk_ref)!=12000000u){out("DEEP: clock not ready\r\n");return;}
  out("DEEP: USB may disconnect; press a physical key to wake\r\n");
  console.flush(); sleep_ms(100);
  consoleEnabled=false;
  sleeping=true; updateLED();
  __atomic_store_n(&lowScan,true,__ATOMIC_RELEASE);
  __atomic_store_n(&deepPark,true,__ATOMIC_RELEASE);
  __atomic_store_n(&clockPause,true,__ATOMIC_RELEASE);
  uint32_t t=micros();
  while(!__atomic_load_n(&clockPaused,__ATOMIC_ACQUIRE)){
    if((uint32_t)(micros()-t)>100000){
      __atomic_store_n(&clockPause,false,__ATOMIC_RELEASE);
      __atomic_store_n(&deepPark,false,__ATOMIC_RELEASE);
      consoleEnabled=true;wakeDisplay();out("DEEP: core1 park timeout\r\n");return;
    }
  }
  allOff(); gpio_clr_mask(KEY_ROW_MASK); gpio_set_dir_out_masked(KEY_ROW_MASK);
  sleep_us(100);
  if(columnsReleased()){
    tud_disconnect();
    sleep_ms(30);
    uint32_t irq=save_and_disable_interrupts();
    for(auto p:COL_PINS)gpio_set_dormant_irq_enabled(p,GPIO_IRQ_LEVEL_LOW,true);
    // Both cores are parked or running from XOSC before PLL shutdown.
    clock_configure(clk_sys,CLOCKS_CLK_SYS_CTRL_SRC_VALUE_CLK_REF,0,12000000u,12000000u);
    clock_configure(clk_peri,0,CLOCKS_CLK_PERI_CTRL_AUXSRC_VALUE_CLK_SYS,12000000u,12000000u);
    clock_stop(clk_usb); clock_stop(clk_adc); clock_stop(clk_rtc);
    pll_deinit(pll_sys); pll_deinit(pll_usb);
    if(columnsReleased()) xosc_dormant();
    for(auto p:COL_PINS)gpio_set_dormant_irq_enabled(p,GPIO_IRQ_LEVEL_LOW,false);
    // Restore the clocks explicitly; clocks_init() is not a public SDK API.
    pll_init(pll_usb, 1, 480000000u, 5, 2);
    clock_configure(clk_usb, 0, CLOCKS_CLK_USB_CTRL_AUXSRC_VALUE_CLKSRC_PLL_USB, 48000000u, 48000000u);
    clock_configure(clk_adc, 0, CLOCKS_CLK_ADC_CTRL_AUXSRC_VALUE_CLKSRC_PLL_USB, 48000000u, 48000000u);
    clock_configure(clk_rtc, 0, CLOCKS_CLK_RTC_CTRL_AUXSRC_VALUE_CLKSRC_PLL_USB, 48000000u, 46875u);
    // Reinitialise PLL_SYS via the SDK, including when its old rate was 12 MHz.
    if (!set_sys_clock_khz(awakeHz/1000u, false)) {
      set_sys_clock_khz(125000u, true);
    }
    clock_configure(clk_peri, 0, CLOCKS_CLK_PERI_CTRL_AUXSRC_VALUE_CLK_SYS,
                    clock_get_hz(clk_sys), clock_get_hz(clk_sys));
    awakeHz=clock_get_hz(clk_sys);
    restore_interrupts(irq);
    // USB pull-up stays disconnected until the clocks and core1 are ready.
    usbRecovered=true;
  }
  allOff();
  __atomic_store_n(&keyEvent,0,__ATOMIC_RELEASE);
  __atomic_store_n(&clockPause,false,__ATOMIC_RELEASE);
  while(__atomic_load_n(&clockPaused,__ATOMIC_ACQUIRE)) tight_loop_contents();
  __atomic_store_n(&deepPark,false,__ATOMIC_RELEASE);
  wakeDisplay();
  if(usbRecovered){
    // Do not wait for a host or DTR: standalone keypad must remain usable.
    tud_connect();
  }
  consoleEnabled=true;
  out("DEEP: awake; ACT retained\r\n");display();
#else
  out("DEEP: RP2040 only\r\n");
#endif
}
static void apoStatus(){
  uint32_t elapsed=(uint32_t)(millis()-lastActivity)/1000;
  console.printf("APO %s / %s / timeout=%lu s / idle=%lu s\r\n",apoEnabled?"ON":"OFF",sleeping?"SLEEP":"AWAKE",(unsigned long)apoSeconds,(unsigned long)elapsed);
  console.printf("CLOCK current=%lu Hz / awake=%lu Hz / mode=DORMANT\r\n",(unsigned long)clock_get_hz(clk_sys),(unsigned long)awakeHz);
}
static void serviceAPO(){
  if(apoEnabled && !keyMatrixTest && !sleeping && !loading && !len && !overflow &&
     !__atomic_load_n(&keyEvent,__ATOMIC_ACQUIRE) &&
     fault<0 && idlePhase()>=0 && !(act_reg->flags&F_KEY) && !(act_reg->s&(1u<<15)) &&
     (uint32_t)(millis()-lastActivity)>=apoSeconds*1000UL){
    deepSleep();lastActivity=millis();out("> ");
  }
}
// Separate versioned configuration; never overwrite the ROM file.
static bool configSafe=false;
static void configStatus(){
  console.printf("CONFIG %s / SPEED %s / %u words/s\r\n",configSafe?"SAFE":"NORMAL",originalSpeed?"ORIGINAL":"TURBO",wordRate);
  apoStatus();
}
static bool loadConfig(){
  if(!fsOK)return false;
  File f=LittleFS.open("/hp31e.cfg","r"); if(!f)return false;
  char b[96]={}; size_t n=f.size();
  bool ok=n>0 && n<sizeof(b) && f.read((uint8_t*)b,n)==n; f.close();
  unsigned v=0,o=0,r=0,e=0,t=0,m=0; char extra;
  if(!ok)return false;
  int fields=sscanf(b,"HP31CFG %u %u %u %u %u %u %c",&v,&o,&r,&e,&t,&m,&extra);
  // V1: ignore obsolete sleep clock. V2: no sleep clock field.
  if(v==3){
    unsigned on=0,frame=0,split=0;
    if(sscanf(b,"HP31CFG %u %u %u %u %u %u %u %u %c",&v,&o,&r,&e,&t,&on,&frame,&split,&extra)!=8 || o>1 || r<1000 || r>10000 || e>1 || t<1 || t>86400 || on<50 || on>1000 || frame<1000 || frame>20000 || split<1 || split>10)return false;
    originalSpeed=o;wordRate=r;apoEnabled=e;apoSeconds=t;
    mutex_enter_blocking(&ledMutex);ledOnUs=on;ledFrameUs=frame;ledMaxOn=split;mutex_exit(&ledMutex);return true;
  }
  if(!((v==1 && fields==6 && (m==0 || m==12 || m==24 || m==48)) || (v==2 && fields==5 && sscanf(b,"HP31CFG %u %u %u %u %u %c",&v,&o,&r,&e,&t,&extra)==5)) ||
     o>1 || r<1000 || r>10000 || e>1 || t<1 || t>86400)return false;
  originalSpeed=o; wordRate=r; apoEnabled=e; apoSeconds=t;
  return true;
}
static bool saveConfig(){
  if(!__atomic_load_n(&ledReady,__ATOMIC_ACQUIRE))return false;
  if(!fsOK){out("CONFIG SAVE FAILED: FS unavailable\r\n");return false;}
  unsigned on,frame,split;mutex_enter_blocking(&ledMutex);on=ledOnUs;frame=ledFrameUs;split=ledMaxOn;mutex_exit(&ledMutex);
  char b[96]; int n=snprintf(b,sizeof(b),"HP31CFG 3 %u %u %u %lu %u %u %u\n",(unsigned)originalSpeed,wordRate,(unsigned)apoEnabled,(unsigned long)apoSeconds,on,frame,split);
  File f=LittleFS.open("/hp31e.cfg.tmp","w"); if(!f){out("CONFIG SAVE FAILED\r\n");return false;}
  bool ok=n>0 && n<(int)sizeof(b) && f.write((const uint8_t*)b,n)==(size_t)n; f.close();
  if(ok)ok=LittleFS.rename("/hp31e.cfg.tmp","/hp31e.cfg");
  out(ok?"CONFIG SAVED\r\n":"CONFIG SAVE FAILED\r\n"); return ok;
}
static void configDefaults(){originalSpeed=true;wordRate=3214;apoEnabled=true;apoSeconds=10;if(__atomic_load_n(&ledReady,__ATOMIC_ACQUIRE)){mutex_enter_blocking(&ledMutex);ledOnUs=500;ledFrameUs=6500;ledMaxOn=10;mutex_exit(&ledMutex);}}
static void ledStatus(){
  mutex_enter_blocking(&ledMutex);
  unsigned on=ledOnUs, frame=ledFrameUs, split=ledMaxOn;
  mutex_exit(&ledMutex);
  unsigned worst=DIGITS*((10+split-1)/split)*on;
  console.printf("LED ON %u us / FRAME %u us / SPLIT %u / DIGITS %u\r\n",on,frame,split,(unsigned)DIGITS);
  console.printf("Worst-case LED scan %u us (+ overhead); frame is a minimum period\r\n",worst);
  if(worst>=frame) out("NOTE: actual frame may exceed setting\r\n");
}
static void ledSet(unsigned field,unsigned value){
  mutex_enter_blocking(&ledMutex);
  if(field==0)ledOnUs=value;
  else if(field==1)ledFrameUs=value;
  else if(field==2)ledMaxOn=value;
  else {ledOnUs=500;ledFrameUs=6500;ledMaxOn=10;}
  mutex_exit(&ledMutex);
  ledStatus();
}

// V0.11.2: startup-only setup menu, independent of ACT ROM.
static unsigned menuPage=0;
static bool oldSpeed,oldApo; static uint32_t oldSeconds,oldOn;
static uint32_t menuMessageUntil=0;
static uint16_t menuGlyph(char c){
  switch(c){case 'G':return 0x3d;case 'm':return 0x55;case 'Y':return 0x6e;case 'S':return 0x6d;case 't':return 0x78;case 'U':return 0x3e;
  case 'd':return 0x5e;case 'b':return 0x7c;case 'A':return 0x77;
  case 'F':return 0x71;case 'n':return 0x54;case 'L':return 0x38;
  case 'C':return 0x39;case 'I':return 0x06;case 'V':return 0x3e;
  default:return glyph(c);}
}
static void menuText(const char *s){
  uint16_t next[DIGITS]={};for(unsigned i=0;i<DIGITS && s[i];++i)next[i]=menuGlyph(s[i]);
  mutex_enter_blocking(&ledMutex);memcpy(pending,next,sizeof(next));pendingSign=false;mutex_exit(&ledMutex);
}
static void menuDraw(){
  char b[24];unsigned on;
  mutex_enter_blocking(&ledMutex);on=ledOnUs;mutex_exit(&ledMutex);
  switch(menuPage){
    case 0:snprintf(b,sizeof(b),"SPd   %s",originalSpeed?"Lo":"HI");break;
    case 1:snprintf(b,sizeof(b),"br    %4u",on);break;
    case 2:if(apoEnabled)snprintf(b,sizeof(b),"APo %6lu",(unsigned long)apoSeconds);else strcpy(b,"APo    oFF");break;
    case 3:strcpy(b,"SAVE");break;
    default:strcpy(b,"End");break;
  }menuText(b);console.printf("MENU: %s\r\n",b);
}
static void menuEnter(){
  if(!__atomic_load_n(&ledReady,__ATOMIC_ACQUIRE)){out("LED NOT READY\r\n");return;}
  oldSpeed=originalSpeed;oldApo=apoEnabled;oldSeconds=apoSeconds;
  mutex_enter_blocking(&ledMutex);oldOn=ledOnUs;mutex_exit(&ledMutex);
  menuActive=true;menuPage=0;menuMessageUntil=millis()+2000;menuText("SEtUP");
  __atomic_store_n(&keyEvent,0,__ATOMIC_RELEASE);
  out("SETUP: + next, 2 change, ENTER confirm, CLX cancel\r\n");
}
static void menuExit(bool cancel){
  if(cancel){originalSpeed=oldSpeed;apoEnabled=oldApo;apoSeconds=oldSeconds;
    mutex_enter_blocking(&ledMutex);ledOnUs=oldOn;mutex_exit(&ledMutex);}
  menuActive=false;lastActivity=millis();updateLED();out("SETUP EXIT\r\n> ");
}
static void menuKey(uint8_t k){
  if(k==4){menuExit(true);return;}
  menuMessageUntil=0;
  if(k==3){menuPage=(menuPage+1)%5;}
  else if(k==1){
    if(menuPage==0)originalSpeed=!originalSpeed;
    if(menuPage==1){const unsigned levels[]={100,200,350,500,650};
      mutex_enter_blocking(&ledMutex);unsigned i=0;while(i<5 && levels[i]<=ledOnUs)++i;ledOnUs=levels[i%5];mutex_exit(&ledMutex);}
    if(menuPage==2){const unsigned times[]={10,30,60,300,600,1800};
      if(!apoEnabled){apoEnabled=true;apoSeconds=times[0];}else{unsigned i=0;while(i<6 && times[i]<=apoSeconds)++i;if(i==6)apoEnabled=false;else apoSeconds=times[i];}}
  }else if(k==2){
    if(menuPage==3){if(saveConfig()){oldSpeed=originalSpeed;oldApo=apoEnabled;oldSeconds=apoSeconds;mutex_enter_blocking(&ledMutex);oldOn=ledOnUs;mutex_exit(&ledMutex);menuText("SAVEd");}else menuText("Err");menuMessageUntil=millis()+1500;return;}
    if(menuPage==4){menuExit(false);return;}menuPage=(menuPage+1)%5;
  }menuDraw();
}
static void menuService(){
  if(menuMessageUntil && (int32_t)(millis()-menuMessageUntil)>=0){menuMessageUntil=0;menuDraw();}
  uint8_t k=__atomic_exchange_n(&keyEvent,0,__ATOMIC_ACQ_REL);if((k=menuEvent(k)))menuKey(k);
  // Console test keys; never forward menu input to ACT.
  while(menuActive && console.available()){int c=console.read();if(c=='+')menuKey(3);else if(c=='2')menuKey(1);else if(c=='e'||c=='E')menuKey(2);else if(c=='c'||c=='C')menuKey(4);}
}


// V0.11.3: independent LED timing game. No ACT register or config changes.
static unsigned gameScore=0, gameBest=0, gamePos=0;
static int gameDir=1;
static uint8_t gameState=0; // 0 intro, 1 ready, 2 playing, 3 hit, 4 miss
static uint32_t gameDue=0, gameActivity=0;
static void gameDraw(){
  uint16_t next[DIGITS]={};
  next[4]=0x01|0x08; // target brackets
  next[gamePos]|=0x40;
  mutex_enter_blocking(&ledMutex);memcpy(pending,next,sizeof(next));pendingSign=false;mutex_exit(&ledMutex);
}
static void gameEnter(){
  if(!__atomic_load_n(&ledReady,__ATOMIC_ACQUIRE))return;
  wakeDisplay();gameActive=true;gameScore=0;gameState=0;gameActivity=millis();gameDue=gameActivity+2000;
  __atomic_store_n(&keyEvent,0,__ATOMIC_RELEASE);menuText("GAnE");
  out("GAME: ENTER start/stop, 2 restart, CLX exit\r\n");
}
static void gameStart(bool reset){
  if(reset)gameScore=0;
  gamePos=0;gameDir=1;gameState=2;gameDue=millis()+220;gameDraw();
}
static void gameKey(uint8_t k){
  gameActivity=millis();
  if(k==4){gameActive=false;lastActivity=millis();updateLED();out("GAME EXIT\r\n> ");return;}
  if(gameState==0)return;
  if(k==1){gameStart(true);return;}
  if(k!=2)return;
  if(gameState==1 || gameState==4){gameStart(true);return;}
  if(gameState!=2)return;
  char b[16];
  if(gamePos==4){++gameScore;if(gameScore>gameBest)gameBest=gameScore;gameState=3;snprintf(b,sizeof(b),"HIt %6u",gameScore);gameDue=millis()+800;}
  else {gameState=4;snprintf(b,sizeof(b),"End %6u",gameScore);console.printf("SCORE %u / BEST %u\r\n",gameScore,gameBest);}
  menuText(b);
}
static void gameService(){
  uint8_t k=__atomic_exchange_n(&keyEvent,0,__ATOMIC_ACQ_REL);if((k=menuEvent(k)))gameKey(k);
  while(gameActive && console.available()){int c=console.read();if(c=='e'||c=='E')gameKey(2);else if(c=='2')gameKey(1);else if(c=='c'||c=='C')gameKey(4);}
  if(!gameActive)return;
  uint32_t now=millis();
  if((uint32_t)(now-gameActivity)>=120000){gameKey(4);return;}
  if((int32_t)(now-gameDue)<0)return;
  if(gameState==0){gameState=1;menuText("rEAdY");}
  else if(gameState==3){gameStart(false);}
  else if(gameState==2){if(gamePos==9)gameDir=-1;else if(gamePos==0)gameDir=1;gamePos=(unsigned)((int)gamePos+gameDir);unsigned interval=gameScore>=18?40:220-gameScore*10;gameDue=now+interval;gameDraw();}
}

static void command(char *s){while(isspace((unsigned char)*s))++s;size_t end=strlen(s);while(end && isspace((unsigned char)s[end-1]))s[--end]=0;for(char *q=s;*q;q++)*q=tolower((unsigned char)*q);unsigned a,b;char extra; if(!strcmp(s,"matrix on")){keyMatrixTest=true;out("MATRIX TEST ON (APO paused)\r\n");}else if(!strcmp(s,"matrix off")){keyMatrixTest=false;out("MATRIX TEST OFF\r\n");}else if(!strcmp(s,"game")){gameEnter();}else if(!strcmp(s,"menu")){menuEnter();}else if(!strcmp(s,"led status")){ledStatus();}else if(!strcmp(s,"led defaults")){ledSet(3,0);}else if(sscanf(s,"led on %u %c",&a,&extra)==1 && a>=50 && a<=1000){ledSet(0,a);}else if(sscanf(s,"led frame %u %c",&a,&extra)==1 && a>=1000 && a<=20000){ledSet(1,a);}else if(sscanf(s,"led split %u %c",&a,&extra)==1 && a>=1 && a<=10){ledSet(2,a);}else if(!strcmp(s,"config save")){saveConfig();}else if(!strcmp(s,"config status")){configStatus();}else if(!strcmp(s,"config load")){wakeDisplay();out(loadConfig()?"CONFIG LOADED\r\n":"CONFIG LOAD FAILED\r\n");configStatus();}else if(!strcmp(s,"config defaults")){wakeDisplay();configDefaults();configStatus();}else if(!strcmp(s,"apo on")){apoEnabled=true;wakeDisplay();apoStatus();}else if(!strcmp(s,"apo off")){apoEnabled=false;wakeDisplay();apoStatus();}else if(!strcmp(s,"apo status")){apoStatus();}else if(sscanf(s,"apo %u %c",&a,&extra)==1 && a>=1 && a<=86400){apoSeconds=a;apoEnabled=true;wakeDisplay();apoStatus();}else if(!strcmp(s,"deep sleep")||!strcmp(s,"sleep")){deepSleep();}else if(!strcmp(s,"fsformat yes")){LittleFS.end();fsOK=LittleFS.format()&&LittleFS.begin();out(fsOK?"FS READY\r\n":"FS FAILED\r\n");}else if(!strcmp(s,"load")){loading=true;romCount=0;memset(program,0,sizeof(program));out("Send HP31E_ROM.txt now\r\n");}else if(!strcmp(s,"boot")){bootROM();}else if(!strcmp(s,"save"))saveROM();else if(!strcmp(s,"restore")){if(restoreROM())bootROM();else out("RESTORE FAILED\r\n");}else if(!strcmp(s,"full on")){if(validROM() && pressKey(0220)&&pressKey(0064)&&pressKey(0240)){out("FULL: ROM FIX 9 / 10 DIGITS\r\n");display();}}else if(!strcmp(s,"full off")||!strncmp(s,"page ",5)){out("PAGING DISABLED: 10 DIGITS\r\n");}else if(!strcmp(s,"debug on")){debugEnabled=true;out("DEBUG ON\r\n");}else if(!strcmp(s,"debug off")){debugEnabled=false;trace=false;keyTraceActive=false;out("DEBUG OFF\r\n");}else if(!strcmp(s,"keytrace on")){keyTraceEnabled=true;debugEnabled=true;out("KEY TRACE ON\r\n");}else if(!strcmp(s,"keytrace off")){keyTraceEnabled=false;out("KEY TRACE OFF\r\n");}else if(!strcmp(s,"exec ack")){keyExecMode=EXEC_ACK;out("EXEC ACK\r\n");}else if(!strcmp(s,"exec auto")){keyExecMode=EXEC_AUTO;out("EXEC AUTO\r\n");}else if(!strcmp(s,"exec fixed")){keyExecMode=EXEC_FIXED;out("EXEC FIXED\r\n");}else if(!strcmp(s,"speed original")){originalSpeed=true;console.printf("SPEED ORIGINAL: %u words/s (nominal)\r\n",wordRate);}else if(!strcmp(s,"speed turbo")){originalSpeed=false;out("SPEED TURBO\r\n");}else if(sscanf(s,"speed rate %u %c",&a,&extra)==1&&a>=1000&&a<=10000){wordRate=a;originalSpeed=true;console.printf("SPEED ORIGINAL: %u words/s\r\n",wordRate);}else if(!strcmp(s,"speed status")){console.printf("SPEED %s / %u words/s nominal\r\n",originalSpeed?"ORIGINAL":"TURBO",wordRate);}else if(!strcmp(s,"speed")){if(!validROM()||trace){out("Boot ROM and disable trace first\r\n");return;}auto backup=*act_reg;unsigned long oldcycles=cycles;auto oldfault=fault;auto oldcrc=crc;auto oldop=last_opcode;bool savedSpeed=originalSpeed;originalSpeed=false;unsigned long t=micros();runWords(100000);unsigned long dt=micros()-t;originalSpeed=savedSpeed;unsigned long n=cycles-oldcycles;*act_reg=backup;cycles=oldcycles;fault=oldfault;crc=oldcrc;last_opcode=oldop;console.printf("%lu words / %lu us = %.0f words/s\r\n",n,dt,dt?1e6*n/dt:0.0);}else if(!strcmp(s,"display"))display();else if(!strcmp(s,"romcheck")){for(unsigned start=0;start<2048;start+=1024){unsigned c=1023;for(unsigned i=start;i<start+1024;i++){unsigned w=program[i];for(int j=0;j<10;j++,w>>=1){unsigned b=c&1;c>>=1;if(b^(w&1))c^=0x331;}}console.printf("ROM %04o CRC=%04o %s\r\n",start,c,c==0x78?"PASS":"FAIL");}}else if(!strcmp(s,"help")){out("help reset regs status step [n] run n trace on/off test\r\nmatrix on | matrix off (raw key positions, no ACT input)\r\nled on 50..1000 | led frame 1000..20000 (us) | led split 1..10 | led status | led defaults\r\nconfig save | config load | config status | config defaults\r\napo on | apo off | apo status | apo SECONDS (1..86400) | deep sleep (alias: sleep; physical wake)\r\nrom ADDR WORD (octal, bank1 starts 10000) | pc ADDR (octal)\r\nclear | key CODE (octal) | release\r\nload | boot | display | romcheck | calculator keys: 0..9 enter + - * / sqrt etc.\r\nfull on (FIX 9) | 10-digit display (no paging)\r\ndebug on | debug off | keytrace on | keytrace off | exec ack | exec auto | exec fixed | save | restore | speed (turbo benchmark) | speed original | speed turbo | speed status | speed rate 1000..10000 | fix | sci | pi | log | 10^x | deg rad grd | sin cos tan asin acos atan | lastx mant clearall clearreg clearstk rect polar todeg torad toin tomm tofahrenheit tocelsius tolbm tokg\r\nfsformat YES (erases filesystem) | TEST destroys RAM ROM only; restore reloads saved ROM.\r\n");}else if(!strcmp(s,"reset")){resetCPU();status();}else if(!strcmp(s,"regs"))regs();else if(!strcmp(s,"status"))status();else if(!strcmp(s,"trace on")){trace=true;debugEnabled=true;out("OK\r\n");}else if(!strcmp(s,"trace off")){trace=false;out("OK\r\n");}else if(!strcmp(s,"clear")){memset(program,0,sizeof(program));resetCPU();out("OK\r\n");}else if(!strcmp(s,"test")){memset(program,0,sizeof(program));unsigned f=tests();memset(program,0,sizeof(program));console.printf("SELF TEST: %s (%u failures)\r\n",f?"FAIL":"PASS",f);}else if(loading&&sscanf(s,"%o %o %c",&a,&b,&extra)==2&&a==romCount&&a<2048&&b<1024){program[a]=b;if(++romCount%256==0)console.printf("Loaded %u words\r\n",romCount);if(romCount==2048){loading=false;out("ROM transfer complete; run romcheck\r\n");}}else if(sscanf(s,"rom %o %o %c",&a,&b,&extra)==2&&a<8192&&b<1024){program[a]=b;out("OK\r\n");}else if(sscanf(s,"pc %o %c",&a,&extra)==1&&a<4096){act_reg->pc=a;act_reg->inst_state=norm;fault=-1;status();}else if(sscanf(s,"key %o %c",&a,&extra)==1&&a<256){act_reg->key_buf=a;act_reg->flags|=F_KEY;out("OK\r\n");}else if(!strcmp(s,"release")){woodstock_release_key();out("OK\r\n");}else if(!strcmp(s,"step")||sscanf(s,"step %u %c",&a,&extra)==1||sscanf(s,"run %u %c",&a,&extra)==1){if(!strcmp(s,"step"))a=1;if(a<1||a>100000){out("Range 1..100000\r\n");return;}while(a--&&tick()){}status();}else if(loading){loading=false;out("ROM transfer aborted: unexpected line; load again\r\n");}else if(!calcKey(s))out("Unknown/invalid command. Type help.\r\n");}
void setup(){
  awakeHz=clock_get_hz(clk_sys);console.begin(9600);resetCPU();
  LittleFSConfig cfg;cfg.setAutoFormat(false);LittleFS.setConfig(cfg);fsOK=LittleFS.begin();
  uint32_t start=millis();
  while(!__atomic_load_n(&ledReady,__ATOMIC_ACQUIRE) && (uint32_t)(millis()-start)<1000) sleep_ms(1);
  configSafe=!__atomic_load_n(&ledReady,__ATOMIC_ACQUIRE) || safeBootKey;
  out("\r\nHP-31E TURBO V0.11.5 (FULL MATRIX / A- / GAME / SETUP / AUTO DORMANT)\r\n");
  if(configSafe){configDefaults();apoEnabled=false;out("SAFE BOOT: saved config ignored; APO OFF\r\n");}
  else out(loadConfig()?"CONFIG LOADED\r\n":"CONFIG DEFAULTS (no valid saved config)\r\n");
  if(restoreROM())bootROM();else out("No saved ROM. load then save. If FS unavailable use fsformat YES.\r\n");
  configStatus();lastActivity=millis();if(!configSafe && menuBootKey)menuEnter();else if(!configSafe && gameBootKey)gameEnter();else out("> ");
}
static void serviceHardwareKey(){
  uint8_t event=__atomic_exchange_n(&keyEvent,0,__ATOMIC_ACQ_REL);
  if(!event || event>KEY_ROWS*KEY_COLS)return;
  lastActivity=millis();
  unsigned row=(event-1)/KEY_COLS,col=(event-1)%KEY_COLS;
  const char *name=KEY_NAMES[row][col];
  console.printf("[KEY] K%u KR%u : %s\r\n",row+1,col+1,name?name:"UNMAPPED");
  if(keyMatrixTest || !name || loading || fault>=0 || !validROM() || len || overflow)return;
  calcKey(name);
  lastActivity=millis();
  updateLED();
  out("> ");
}
void loop(){if(gameActive){gameService();return;}if(menuActive){menuService();return;}updateLED();serviceHardwareKey();while(console.available()){int c=console.read();if(!sleeping)lastActivity=millis();if(c=='\r'||c=='\n'){if(!len&&!overflow)continue;if(!loading)out("\r\n");line[len]=0;if(overflow)out("Line too long\r\n");else {
  command(line);
}if(!sleeping)lastActivity=millis();updateLED();len=0;overflow=false;if(!loading)out("> ");if(menuActive || gameActive)return;}else if(c==8||c==127){if(len){len--;out("\b \b");}}else if(c>=32&&c<127){if(len<sizeof(line)-1){line[len++]=c;if(!loading)console.write(c);}else overflow=true;}}serviceAPO();}
