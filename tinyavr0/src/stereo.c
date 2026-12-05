/*
ピン

WAVE: tX02 ? PA2 : PB2
LED: PA3
SW : PA7
*/

#ifdef STEREO

#include <avr/io.h>
#include <avr/interrupt.h>
#include <avr/sleep.h>
#include "seq.h"
#include "depmel/sf.h"
#include "depmel/sh.h"
#include "depmel/sw.h"
#include "depmel/sakurai.h"
#include "depmel/uta3san.h"

#define MTRKS 4
#define BTN_DOWN ~VPORTB.IN&(1<<3)
#define FOR(X) for(uint8_t i=0;i<X;i++)
void wait(){while(!(TCB0.INTFLAGS&TCB_CAPT_bm));TCB0.INTFLAGS=1;}// TCB0待ち(25us) 1書いて解除
#ifdef DOORBELL
	#define wait_btn()
#else
	void wait_btn(){while(BTN_DOWN)FOR(255)wait();}// 0.025*255=6.375ms
#endif

const uint16_t n0[]={2446,2309,2179,2057,1942,1833,1730,1633,1541,1455,1373,1296};// C0~B0
#ifdef DOORBELL
	uint8_t BTNSTAT=0;
#endif

static void sleep(){
			PORTA.OUTCLR=0b1000000;
	uint8_t d=VPORTA.DIR;VPORTA.DIR=0b1000000;sei();SLPCTRL.CTRLA=SLPCTRL_SMODE_PDOWN_gc|SLPCTRL_SEN_bm;sleep_cpu();cli();
			PORTA.OUTSET=0b1000000;
	wait_btn();VPORTA.DIR=d;}// avr/sleep.hが仕事しないので手動設定
ISR(PORTB_PORT_vect){PORTB.INTFLAGS=PORT_INT3_bm;}// リセット必須

static void blink(uint8_t x){FOR(8){if((x>>i)&1)PORTA.OUTSET=0b10000000;else PORTA.OUTCLR=0b10000000;for(uint16_t j=0;j<2500;j++)wait();}}// 下位bitから読み込み MSBの状態のまま離脱 1/16秒*8

static void play(const uint8_t *s){
	static const uint8_t
	*p[MTRKS],*_p[MTRKS];// チャネルポインタ ループ用に二重保存
	static uint8_t
	t[MTRKS<<1]={},_t[MTRKS],// 音価
	cfg[MTRKS]={},_v[MTRKS],// 設定項目 音量
	ntrks,// 有効トラック数
	out,
	out_;
	uint16_t
	h=(*s++<<8)|(*s++),// ヘッダ
	n[MTRKS]={},_n[MTRKS],// 音高
	env,// 減衰カウンタ
	dt=24e5/(h>>5),_dt;// 最小音価 40000*60/TPM

	#ifdef DOORBELL
		h&=0xfe;// ループフラグ下げ
		uint8_t *_s=s;// 頭出し用に二重保存
		head:s=_s;
	#endif

	ntrks=0;
	while(ntrks<MTRKS){if(*s++==0){if(*s==0)break;p[ntrks++]=s;}}// チャネル数&ポインタ読取
	while(1){
		_dt=ntrks;env=1;FOR(ntrks){_p[i]=p[i];_t[i]=0;}// 初期化
		while(1){
			if(--_dt<ntrks){
				if(*_p[_dt]&&!_t[_dt]--){
					while(!(*_p[_dt]&0x80)){
						if(*_p[_dt]>>6==1)t[(_dt<<1)|((*_p[_dt]>>5)&1)]=*_p[_dt]&0x1f;// 音価メモリ変更
						else if(*_p[_dt]>>5==1)cfg[_dt]=*_p[_dt]&0x1f;// 設定項目変更
						else if(*_p[_dt]==1)goto dc;// 終了フラグ
						_p[_dt]++;
					}
					_t[_dt]=t[(_dt<<1)|((*_p[_dt]>>6)&1)];// 音価1bit(5bit)
					n[_dt]=(*_p[_dt]&0xf)>11?0:n0[*_p[_dt]&0xf]>>(((*_p[_dt]>>4)&3)+((cfg[_dt]>>3)&1?1:4));// オクターブ2+1bit 音高4bit
					_n[_dt]=0;// 波形カウンタリセット
					_v[_dt]=0xff>>((cfg[_dt]>>2)&1);// 音量 
					_p[_dt]++;
				}
				if(!_dt)_dt=dt;
			}
			out=0;
			out_=0;
			FOR(ntrks){// 矩形波合成 1/4
				if(++_n[i]==n[i])_n[i]=0;
				if(_n[i]<(n[i]>>(((cfg[i]>>1)&1)+1))){
					if(i<(ntrks>>1))out+=_v[i]>>1;
					else out_+=_v[i]>>1;
				}
			}
			if(ntrks==1)out=out_;
			TCA0.SINGLE.CMP0BUF=out;
			TCA0.SINGLE.CMP1BUF=out_;
			if(--env<ntrks){if(!(cfg[env]&1))_v[env]-=(_v[env]>>4);if(!env)env=384;}// 減衰 9.6ms毎
			#ifdef DOORBELL
				if(BTN_DOWN&&!BTNSTAT){BTNSTAT=BTN_DOWN;goto head;}// 再生途中で頭出し
				BTNSTAT=BTN_DOWN;
			#else
				if(BTN_DOWN)goto fin;// ボタン離脱
			#endif
			wait();
		}
		dc:if(!(h&1))break;// ループ
	}
	fin:TCA0.SINGLE.CMP0BUF=0;
	TCA0.SINGLE.CMP1BUF=0;
	wait_btn();
	#ifdef DOORBELL
		if(BTN_DOWN){PORTB.PIN3CTRL^=PORT_INVEN_bm;sleep();PORTB.PIN3CTRL^=PORT_INVEN_bm;}
	#endif
}

void main(){
	// TCA0 疑似DAC 可能な限り高速な方が良い 20MHz/(8bit=2**8)=78.125kHz
	TCA0.SINGLE.CTRLA=TCA_SINGLE_ENABLE_bm;// 分周無し TCA有効
	TCA0.SINGLE.CTRLB=TCA_SINGLE_CMP0EN_bm|TCA_SINGLE_CMP1EN_bm|TCA_SINGLE_WGMODE_SINGLESLOPE_gc;// TCA0 wo0,1有効 単傾斜PWM
	TCA0.SINGLE.PER=0xff;// TOP 8bit

	// TCB0 波形生成 これが解像度 可聴域上端の2倍弱あれば何とかなる 20MHz/500=40kHz
	TCB0.CTRLA=TCB_ENABLE_bm;// 分周無し TCB有効
	// TCB0.CTRLB=TCB_CNTMODE_INT_gc;// 周期的割り込み動作
	#ifdef OSCCAL
		TCB0.CCMP=F_CPU/1024*(1024+(int8_t)SIGROW.OSC20ERR5V)/40e3-1;
	#else
		TCB0.CCMP=F_CPU/40e3-1;// TOP
	#endif


	_PROTECTED_WRITE(CLKCTRL.MCLKCTRLB,0);// 分周無効化 CPUも周辺機能も20MHz
		PORTA.DIRSET=0b11001000;// 出力: PA3
		PORTA.OUTSET=0b1000;
		PORTB.DIRSET=0b11;// 出力: PB2
	PORTB.PIN3CTRL=PORT_PULLUPEN_bm|PORT_ISC_LEVEL_gc;// PA7 プルアップ ピン割り込みはBOTHEDGESかLEVELじゃなきゃ起きない
			// PORTA.OUTSET=0b1000000;

	while(1){
		// #if 8<=SIZE
			blink(0b00110011);sleep();play(kokyo_no_sora);
			blink(0b00110011);sleep();play(toryanse);
			blink(0b00110011);sleep();play(famima);
			blink(0b00110011);sleep();play(kakko);
			blink(0b00110011);sleep();play(ofuro);
			blink(0b00110011);sleep();play(jingle);play(yobikomi);
			blink(0b00110011);sleep();play(jingle_bell);
			blink(0b00110011);sleep();play(petrouchka);
			blink(0b00110011);sleep();play(nyan);
			blink(0b00110011);sleep();play(small_world);
			blink(0b00110011);sleep();play(kewpie);
			blink(0b00110011);sleep();play(dw3battle);play(dw3level);
			blink(0b00110011);sleep();play(allback);
			blink(0b00110011);sleep();play(gakuseigai_no_kissatenn);
			blink(0b00110011);sleep();play(waltzing_in_the_rain);
			blink(0b00110011);sleep();play(surfboard);
		// #elif 4<=SIZE
		// 	blink(0b00110011);sleep();play(jingle);play(yobikomi);
		// 	blink(0b00110011);sleep();play(jingle_bell);
		// 	blink(0b00110011);sleep();play(petrouchka);
		// #else
		// 	blink(0b00110011);sleep();play(jingle_bell);
		// #endif
		blink(0b00110011);sleep();play(sf_3);
		blink(0b00110011);sleep();play(haru_new);

		blink(0b00110011);sleep();play(sh1);
		blink(0b00110011);sleep();play(sh2);
		blink(0b00110011);sleep();play(sh3);
		blink(0b00110011);sleep();play(sh4);
		blink(0b00110011);sleep();play(sh5);
		blink(0b00110011);sleep();play(sh6);
		blink(0b00110011);sleep();play(sh7);
		blink(0b00110011);sleep();play(sh8);
		blink(0b00110011);sleep();play(sh9);

		blink(0b00110011);sleep();play(gota_del_vient);
		blink(0b00110011);sleep();play(verde_rayo);
		blink(0b00110011);sleep();play(water_crown);
		blink(0b00110011);sleep();play(ciello_estrellado);
		blink(0b00110011);sleep();play(moon_stone);
		blink(0b00110011);sleep();play(rakuraku_tetudou_ryokou);
		blink(0b00110011);sleep();play(mori_no_yousei);
		blink(0b00110011);sleep();play(asatuyu);

		blink(0b00110011);sleep();play(azamino);
		blink(0b00110011);sleep();play(holiday);
		blink(0b00110011);sleep();play(springbox);
		blink(0b00110011);sleep();play(sennro_no_kanata);
		blink(0b00110011);sleep();play(mellow_time);
		blink(0b00110011);sleep();play(cappuccino);
		blink(0b00110011);sleep();play(ogawa_no_seseragi);
		blink(0b00110011);sleep();play(waltzing_in_the_rain2);
		blink(0b00110011);sleep();play(Fillmore);
	}
}

#endif
