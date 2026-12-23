/* mm2_harness.c - runs src/mm2_extras.c's smooth motion on a recorded piece
 * (no window) and dumps what every 240 Hz picture would show.
 *   gcc -std=c11 -O1 -w -I nesrecomp/runner/cyc -I recomp-ui/src -I src tools/mm2_harness.c -o ~/mm2h -lm
 *   ~/mm2h SEG.oam SEG.scroll [FROM TO]  > dump.txt
 * SEG.* from tools/segment_logs.py (build-play/diagnostics/measure/<replay>/).
 * Env: GH_SUM=1 (counts instead of the dump, see main), GH_EASE=0/1 (Quick/Gentle, default 1), GH_GLIDE=0/1, GH_SHOTS=0/1,
 *      GH_RATE (default 240: 4 pictures a frame).
 * Output, per picture of frames FROM..TO (all frames if not given):
 *   P frame phase  bgx bgy  camdx camdy        scenery position (world px)
 *   S frame phase slot y tile attr x  sx sy ok  each visible sprite: OAM, then
 *                                               where it is drawn on screen
 * Mega Man 2 has one band (no HUD split): the stubs give every line the
 * frame's scroll. CHR is stubbed solid. */
#include <stdint.h>
#include <stdbool.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <math.h>
#include <ctype.h>
static uint8_t H_oam[256]; static int H_x, H_y;
static int H_lx[240], H_ly[240];   /* per line, from the scroll log's bands */
#include "cyc_host_extras.h"
#include "cyc_core.h"
#include "cyc_render.h"
const uint8_t *cyc_render_oam(void){return H_oam;}
uint8_t cyc_render_line_mask(int y){(void)y;return 0x1e;}
bool cyc_render_line_sprite16(int y){(void)y;return false;}
uint16_t cyc_render_line_sprite_table(int y){(void)y;return 0;}
uint16_t cyc_render_line_bg_table(int y){(void)y;return 0x1000;}
int cyc_render_line_scroll_x(int y){return H_lx[y<0?0:y>239?239:y];}
int cyc_render_line_scroll_y(int y){return H_ly[y<0?0:y>239?239:y];}
uint8_t cyc_render_chr(uint16_t a){(void)a;return 0xFF;}
uint32_t cyc_render_color(int i){return (uint32_t)i;}
uint8_t cyc_render_palette(int e){(void)e;return 0;}
uint32_t cyc_render_color_value(uint8_t v){return v;}
void cyc_render_capture_background(bool e){(void)e;}
unsigned cyc_extra_scanlines(void){return 0;}
bool cyc_set_extra_scanlines(unsigned n){(void)n;return true;}
bool cyc_render_background(uint32_t *o){(void)o;return false;}
const uint32_t *cyc_render_present(int *w,int *h){*w=*h=0;return NULL;}
const uint8_t *cyc_frame_bg_opaque(void){static uint8_t z[256*240];return z;}
#include "mm2_extras.c"

int main(int argc,char**argv){
  if(argc<3){fprintf(stderr,"usage: mm2h OAM SCROLL [FROM TO]\n");return 2;}
  FILE*fo=fopen(argv[1],"r"),*fs=fopen(argv[2],"r"); if(!fo||!fs){perror("open");return 1;}
  long from = argc>4 ? atol(argv[3]) : -1, to = argc>4 ? atol(argv[4]) : -1;
  s_present_rate = getenv("GH_RATE") ? atoi(getenv("GH_RATE")) : 240;
  s_glide = getenv("GH_GLIDE") ? atoi(getenv("GH_GLIDE")) : 1;
  s_shots = getenv("GH_SHOTS") ? atoi(getenv("GH_SHOTS")) : 0;
  s_ease  = getenv("GH_EASE")  ? atoi(getenv("GH_EASE"))  : 1;
  int per = s_present_rate / 60; if (per < 1) per = 1;
  char lo[4096],ls[1024];
  long ctx=0, cty=0;
  /* GH_SUM=1: no dump; count over the piece, per picture inside a frame:
   * frozen = the game moved it this frame but this picture didn't move it,
   * back = it moved against the game's direction. Sprites are followed by
   * slot when tile+attr are unique in the frame, in the world (drawn screen
   * position + the scenery's drawn camera), so an eased camera is no error. */
  int sum = getenv("GH_SUM") != NULL;
  long bg_pics=0, bg_frozen=0, bg_back=0, sp_pics=0, sp_frozen=0, sp_back=0, sp_big=0;
  double lastbx=0, lastby=0; double lsx[64], lsy[64]; bool lhave[64];
  memset(lhave,0,sizeof lhave);
  uint8_t poam[256]; bool phave=false;
  while(fgets(lo,sizeof lo,fo)){
    if(lo[0]=='#')continue;
    long f; char*p=lo; f=strtol(p,&p,10);
    for(int i=0;i<64;i++){unsigned v=(unsigned)strtoul(p,&p,16);H_oam[i*4]=v>>24;H_oam[i*4+1]=(v>>16)&255;H_oam[i*4+2]=(v>>8)&255;H_oam[i*4+3]=v&255;}
    long sf=-1; int on=0;
    while(sf<f && fgets(ls,sizeof ls,fs)){
      if(ls[0]=='#')continue;
      char b0[64]=""; int x,y;
      if(sscanf(ls,"%ld %*d %*d %*d %63s",&sf,b0)>=2){
        on = sscanf(b0,"0:%d,%d",&x,&y)==2;
        if(on){H_x=x;H_y=y;
          /* every band "line:x,y" of the line: each continues down its picture */
          int starts[64],bx[64],by[64],nb=0; char *q=strstr(ls,"0:");
          while(q && nb<64){ int l,xx,yy,nn=0; if(sscanf(q,"%d:%d,%d%n",&l,&xx,&yy,&nn)!=3) break; starts[nb]=l;bx[nb]=xx;by[nb]=yy;nb++; q+=nn; while(*q==' ')q++; if(!isdigit((unsigned char)*q)) break; }
          for(int k2=0;k2<nb;k2++){ int e=k2+1<nb?starts[k2+1]:240; for(int l=starts[k2];l<e&&l<240;l++){ H_lx[l]=bx[k2]; int yy=by[k2]+(l-starts[k2]); H_ly[l]= yy%240 + (by[k2]>=240?240:0); } }
        }
      }
    }
    if(!on){ smooth_reset(); phave=false; memset(lhave,0,sizeof lhave); continue; }
    bands_frame(); glide_frame(s_nband>0, s_cam_dx, s_cam_dy); memcpy(s_snap_oam,H_oam,256);
    ctx += s_cam_dx; cty += s_cam_dy;
    if(from>=0 && (f<from || f>to)) { memcpy(poam,H_oam,256); phave=true; continue; }
    if(sum){
      /* each sprite's predecessor: the nearest same tile+attr sprite of last
       * frame (repeated tiles included: the dog's fireballs), at most 12 px */
      int pred[64]; int ewx[64], ewy[64];
      for(int sl=0;sl<64;sl++){ pred[sl]=-1; const uint8_t*o=H_oam+sl*4; if(o[0]>=0xEF||!phave) continue;
        int best=-1,bd=99;
        for(int j=0;j<64;j++){const uint8_t*q=poam+j*4; if(q[0]>=0xEF||q[1]!=o[1]||q[2]!=o[2])continue;
          int d=abs(q[3]-o[3])+abs(q[0]-o[0]); if(d<bd){bd=d;best=j;}}
        if(best>=0 && bd<=12){ pred[sl]=best; ewx[sl]=o[3]-poam[best*4+3]+s_cam_dx; ewy[sl]=o[0]-poam[best*4]+s_cam_dy; }
      }
      double cur_x[64], cur_y[64];
      for(int ph=0; ph<per; ++ph){
        double phase=(double)ph/per;
        double bx=ctx-band_offset(s_cam_band,phase), by=cty-band_offset_y(s_cam_band,phase);
        if(ph>0){
          int gx=s_cam_dx, gy=s_cam_dy;
          if(gx||gy){ bg_pics++; double sx=bx-lastbx, sy=by-lastby;
            if(fabs(sx)<0.01 && fabs(sy)<0.01) bg_frozen++;
            if(sx*gx<-0.01 || sy*gy<-0.01) bg_back++; }
        }
        lastbx=bx; lastby=by;
        for(int sl=0;sl<64;sl++){const uint8_t*o=H_oam+sl*4; if(o[0]>=0xEF) continue;
          double gx,gy; sprite_glide_offset(sl,phase,&gx,&gy);
          double wx=o[3]+gx+bx, wy=o[0]+gy+by;           /* drawn, in the world */
          int ex=ewx[sl], ey=ewy[sl];
          bool have = ph==0 ? (pred[sl]>=0 && lhave[pred[sl]]) : true;
          double px_ = ph==0 && pred[sl]>=0 ? lsx[pred[sl]] : cur_x[sl], py_ = ph==0 && pred[sl]>=0 ? lsy[pred[sl]] : cur_y[sl];
          if(pred[sl]>=0 && have && (ex||ey)){
            sp_pics++; double sx=wx-px_, sy=wy-py_;
            if(fabs(sx)<0.01 && fabs(sy)<0.01){ sp_frozen++; if(getenv("GH_EV")) printf("E frozen %ld %d %02x %02x x%d y%d ex%+d ey%+d\n",f,ph,o[1],o[2],o[3],o[0],ex,ey); }
            if(sx*ex<-0.01 || sy*ey<-0.01){ sp_back++; if(getenv("GH_EV")) printf("E back %ld %d %02x %02x x%d y%d ex%+d ey%+d sx%+.2f sy%+.2f\n",f,ph,o[1],o[2],o[3],o[0],ex,ey,sx,sy); }
            if(fabs(sx)>fabs((double)ex)*0.75+0.6 || fabs(sy)>fabs((double)ey)*0.75+0.6){ sp_big++; if(getenv("GH_EV")) printf("E big %ld %d %02x %02x x%d y%d ex%+d ey%+d sx%+.2f sy%+.2f\n",f,ph,o[1],o[2],o[3],o[0],ex,ey,sx,sy); }
          }
          cur_x[sl]=wx; cur_y[sl]=wy;
        }
      }
      /* this frame's last picture, per slot, for next frame's first */
      for(int sl=0;sl<64;sl++){ lhave[sl]= H_oam[sl*4]<0xEF; lsx[sl]=cur_x[sl]; lsy[sl]=cur_y[sl]; }
      memcpy(poam,H_oam,256); phave=true;
      continue;
    }
    for(int ph=0; ph<per; ++ph){
      double phase=(double)ph/per;
      printf("P %ld %d %.3f %.3f %+d %+d\n",f,ph,ctx-band_offset(s_cam_band,phase),cty-band_offset_y(s_cam_band,phase),s_cam_dx,s_cam_dy);
      for(int sl=0;sl<64;sl++){const uint8_t*o=H_oam+sl*4; if(o[0]>=0xEF)continue;
        double gx,gy; sprite_glide_offset(sl,phase,&gx,&gy);
        printf("S %ld %d %d %d %02x %02x %d %.3f %.3f %d\n",f,ph,sl,o[0],o[1],o[2],o[3],o[3]+gx,o[0]+gy,s_gl_ok[sl]);
      }
    }
  }
  if(sum) printf("scenery pictures %ld frozen %ld back %ld | sprite pictures %ld frozen %ld back %ld big %ld\n",
                 bg_pics,bg_frozen,bg_back,sp_pics,sp_frozen,sp_back,sp_big);
  return 0;
}
