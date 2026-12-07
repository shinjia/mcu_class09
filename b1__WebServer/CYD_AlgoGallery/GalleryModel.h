#pragma once
#include <stdint.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
enum ArtMode { LINES, BLOCKS, LIGHT, PARTICLES, ORBITS };
struct Art { ArtMode mode; uint8_t palette, speed, density; uint16_t seconds; char title[25]; };
const Art defaultArt[]={ {LINES,0,2,7,14,"Silk Current"},{BLOCKS,1,1,5,14,"Color District"},{LIGHT,2,2,6,14,"Aurora Window"},{PARTICLES,3,3,8,14,"Star Seeds"},{ORBITS,4,2,6,14,"Small Universe"} };
inline char* tidy(char* p){while(*p==' '||*p=='\t')++p;char* e=p+strlen(p);while(e>p&&(e[-1]==' '||e[-1]=='\t'||e[-1]=='\r'))*--e=0;return p;}
inline bool number(char* p,int lo,int hi,int& out){char* end;long v=strtol(p,&end,10);if(end==p||*tidy(end)||v<lo||v>hi)return false;out=v;return true;}
inline bool readArt(char* raw,Art& r){
 char* p=tidy(raw);if(!*p||*p=='#')return false;
 char* f[6];for(int i=0;i<6;++i){f[i]=p;char* sep=strchr(p,',');if(i<5){if(!sep)return false;*sep=0;p=sep+1;}else if(sep)return false;f[i]=tidy(f[i]);}
 const char* modes[]={"LINES","BLOCKS","LIGHT","PARTICLES","ORBITS"};int k=0;while(k<5&&strcasecmp(f[0],modes[k]))++k;
 int a,b,c,d;if(k==5||!number(f[1],0,4,a)||!number(f[2],1,5,b)||!number(f[3],1,10,c)||!number(f[4],5,120,d))return false;
 size_t n=strlen(f[5]);if(!n||n>24)return false;
 for(size_t i=0;i<n;i++)if(static_cast<unsigned char>(f[5][i])<32||static_cast<unsigned char>(f[5][i])>126)return false;
 r.mode=static_cast<ArtMode>(k);r.palette=a;r.speed=b;r.density=c;r.seconds=d;memcpy(r.title,f[5],n+1);return true;
}
inline bool jpegName(const char* name){size_t n=strlen(name);return (n>=4&&!strcasecmp(name+n-4,".jpg"))||(n>=5&&!strcasecmp(name+n-5,".jpeg"));}
inline bool galleryName(const char* n){if(!n||!*n||*n=='.'||strlen(n)>47||!jpegName(n))return false;for(;*n;n++)if(!((*n>='a'&&*n<='z')||(*n>='A'&&*n<='Z')||(*n>='0'&&*n<='9')||strchr("-_.",*n)))return false;return true;}
