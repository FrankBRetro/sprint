/* gl.c - draws the poses of Staple-y: the few OpenGL calls that his body.c (SpriNTtoMac/apps/stapley) needs, on any computer. See mkart.sh
 * SpriNT.  Copyright (C) 2026 Francis C Bullen.  GNU GPL, version 2 or later: see COPYING */
#include "sprgl/sprgl.h"
#include <stdlib.h>
#include "stapley/stapley.h"
/* what body.c needs of OpenGL: lit triangles with a depth buffer, S x S samples */
#define SS 4
typedef struct{float v[16];}M4; static M4 st[2][32]; static int sp[2],mm=1; static int W,H; static float *zb,*cb;
static float cr[4]={0,0,0,0},spec,shin,ld[2][4],ldiff[2][4],lspec[4],amb[4],col[4],nx,ny,nz; static int light,blend,dmask=1; static int body_only;
typedef struct{float n[3],v[3];}LV; static LV *dl[8]; static int dn[8],rec=-1,prim; static struct{float p[4],c[4],e[3],n[3];}vb[8]; static int vn;
static M4 id(void){M4 m={{0}};m.v[0]=m.v[5]=m.v[10]=m.v[15]=1;return m;}
static M4 mul(M4 a,M4 b){M4 r;int i,j,k;for(i=0;i<4;i++)for(j=0;j<4;j++){float s=0;for(k=0;k<4;k++)s+=a.v[k*4+j]*b.v[i*4+k];r.v[i*4+j]=s;}return r;}
#define T st[mm][sp[mm]]
void glMatrixMode(GLenum m){mm=m==GL_MODELVIEW;} void glLoadIdentity(void){T=id();} void glPushMatrix(void){st[mm][sp[mm]+1]=T;sp[mm]++;} void glPopMatrix(void){sp[mm]--;}
void glTranslatef(float x,float y,float z){M4 m=id();m.v[12]=x;m.v[13]=y;m.v[14]=z;T=mul(T,m);} void glScalef(float x,float y,float z){M4 m=id();m.v[0]=x;m.v[5]=y;m.v[10]=z;T=mul(T,m);}
void glRotatef(float a,float x,float y,float z){float n=sqrtf(x*x+y*y+z*z),c,s;M4 m=id();if(n==0)return;x/=n;y/=n;z/=n;a*=M_PI/180;c=cosf(a);s=sinf(a);
 m.v[0]=x*x*(1-c)+c;m.v[1]=y*x*(1-c)+z*s;m.v[2]=x*z*(1-c)-y*s;m.v[4]=x*y*(1-c)-z*s;m.v[5]=y*y*(1-c)+c;m.v[6]=y*z*(1-c)+x*s;m.v[8]=x*z*(1-c)+y*s;m.v[9]=y*z*(1-c)-x*s;m.v[10]=z*z*(1-c)+c;T=mul(T,m);}
void glFrustum(double l,double r,double b,double t,double n,double f){M4 m={{0}};m.v[0]=2*n/(r-l);m.v[5]=2*n/(t-b);m.v[8]=(r+l)/(r-l);m.v[9]=(t+b)/(t-b);m.v[10]=-(f+n)/(f-n);m.v[11]=-1;m.v[14]=-2*f*n/(f-n);T=mul(T,m);}
void gluLookAt(double ex,double ey,double ez,double x,double y,double z,double a,double b,double c){float f[3]={x-ex,y-ey,z-ez},u[3]={a,b,c},s[3],n;M4 m=id();int i;n=sqrtf(f[0]*f[0]+f[1]*f[1]+f[2]*f[2]);for(i=0;i<3;i++)f[i]/=n;
 s[0]=f[1]*u[2]-f[2]*u[1];s[1]=f[2]*u[0]-f[0]*u[2];s[2]=f[0]*u[1]-f[1]*u[0];n=sqrtf(s[0]*s[0]+s[1]*s[1]+s[2]*s[2]);for(i=0;i<3;i++)s[i]/=n;u[0]=s[1]*f[2]-s[2]*f[1];u[1]=s[2]*f[0]-s[0]*f[2];u[2]=s[0]*f[1]-s[1]*f[0];
 for(i=0;i<3;i++){m.v[i*4]=s[i];m.v[i*4+1]=u[i];m.v[i*4+2]=-f[i];}T=mul(T,m);glTranslatef(-ex,-ey,-ez);}
void glEnable(GLenum w){if(w==GL_LIGHTING)light=1;if(w==GL_BLEND)blend=1;} void glDisable(GLenum w){if(w==GL_LIGHTING)light=0;if(w==GL_BLEND)blend=0;}
void glBlendFunc(GLenum a,GLenum b){} void glDepthMask(GLboolean b){dmask=b;} void glPointSize(float s){} void glClearColor(float r,float g,float b,float a){} void glClear(GLbitfield b){int i;for(i=0;i<W*H;i++)zb[i]=9;memset(cb,0,W*H*16);} void glViewport(int a,int b,int c,int d){}
void glLightfv(GLenum l,GLenum w,const float*v){int i=l-GL_LIGHT0;if(w==GL_POSITION){float n=sqrtf(v[0]*v[0]+v[1]*v[1]+v[2]*v[2]);ld[i][0]=v[0]/n;ld[i][1]=v[1]/n;ld[i][2]=v[2]/n;}else if(w==GL_DIFFUSE)memcpy(ldiff[i],v,16);else memcpy(lspec,v,16);}
void glLightModelfv(GLenum w,const float*v){memcpy(amb,v,16);} void glMaterialf(GLenum f,GLenum w,float v){shin=v;} void glMaterialfv(GLenum f,GLenum w,const float*v){if(w==GL_SPECULAR)spec=v[0];else memcpy(col,v,16);}
GLuint glGenLists(int n){return 1;} void glNewList(GLuint l,GLenum m){rec=l;dl[l]=malloc(sizeof(LV)*8000);dn[l]=0;} void glEndList(void){rec=-1;} 
void glCallList(GLuint l){int i;prim=GL_QUADS;for(i=0;i<dn[l];i++){glNormal3f(dl[l][i].n[0],dl[l][i].n[1],dl[l][i].n[2]);glVertex3f(dl[l][i].v[0],dl[l][i].v[1],dl[l][i].v[2]);}}
void glBegin(GLenum p){prim=p;vn=0;} void glEnd(void){vn=0;} void glNormal3f(float x,float y,float z){nx=x;ny=y;nz=z;} void glColor4f(float r,float g,float b,float a){cr[0]=r;cr[1]=g;cr[2]=b;cr[3]=a;}
static void tri(int a,int b,int c){float x[3],y[3],z[3],A;int i,k[3]={a,b,c},X,Y,x0,x1,y0,y1;for(i=0;i<3;i++){float*p=vb[k[i]].p;x[i]=(p[0]/p[3]+1)*W/2;y[i]=(1-p[1]/p[3])*H/2;z[i]=p[2]/p[3];}
 A=(x[1]-x[0])*(y[2]-y[0])-(x[2]-x[0])*(y[1]-y[0]);if(fabsf(A)<1e-6)return;x0=fmaxf(0,floorf(fminf(x[0],fminf(x[1],x[2]))));x1=fminf(W-1,ceilf(fmaxf(x[0],fmaxf(x[1],x[2]))));y0=fmaxf(0,floorf(fminf(y[0],fminf(y[1],y[2]))));y1=fminf(H-1,ceilf(fmaxf(y[0],fmaxf(y[1],y[2]))));
 for(Y=y0;Y<=y1;Y++)for(X=x0;X<=x1;X++){float px=X+.5f,py=Y+.5f,w0=((x[1]-px)*(y[2]-py)-(x[2]-px)*(y[1]-py))/A,w1=((x[2]-px)*(y[0]-py)-(x[0]-px)*(y[2]-py))/A,w2=1-w0-w1,Z,al,*o;if(w0<0||w1<0||w2<0)continue;Z=w0*z[0]+w1*z[1]+w2*z[2];if(Z>=zb[Y*W+X])continue;if(dmask)zb[Y*W+X]=Z;
  o=cb+(Y*W+X)*4;{float q[4];for(i=0;i<4;i++)q[i]=w0*vb[a].c[i]+w1*vb[b].c[i]+w2*vb[c].c[i];
  if(light){float n[3],h[3],d0,d1,s=0,m;for(i=0;i<3;i++)n[i]=w0*vb[a].n[i]+w1*vb[b].n[i]+w2*vb[c].n[i];m=sqrtf(n[0]*n[0]+n[1]*n[1]+n[2]*n[2])+1e-9;for(i=0;i<3;i++)n[i]/=m;d0=fmaxf(0,n[0]*ld[0][0]+n[1]*ld[0][1]+n[2]*ld[0][2]);d1=fmaxf(0,n[0]*ld[1][0]+n[1]*ld[1][1]+n[2]*ld[1][2]);
   h[0]=ld[0][0];h[1]=ld[0][1];h[2]=ld[0][2]+1;m=sqrtf(h[0]*h[0]+h[1]*h[1]+h[2]*h[2]);if(d0>0)s=powf(fmaxf(0,(n[0]*h[0]+n[1]*h[1]+n[2]*h[2])/m),shin)*spec;for(i=0;i<3;i++)q[i]=fminf(1,col[i]*(amb[i]+d0*ldiff[0][i]+d1*ldiff[1][i])+s*lspec[i]);q[3]=1;}
  al=blend?q[3]:1;if(blend&&body_only)continue;for(i=0;i<3;i++)o[i]=o[i]*(1-al)+q[i]*al;o[3]=o[3]*(1-al)+al;}}}
void glVertex3f(float x,float y,float z){M4 m;float e[4],v[4]={x,y,z,1};int i,j;if(rec>=0){LV*q=&dl[rec][dn[rec]++];q->n[0]=nx;q->n[1]=ny;q->n[2]=nz;q->v[0]=x;q->v[1]=y;q->v[2]=z;return;}
 m=st[1][sp[1]];for(i=0;i<4;i++){e[i]=0;for(j=0;j<4;j++)e[i]+=m.v[j*4+i]*v[j];}for(i=0;i<4;i++){vb[vn].p[i]=0;for(j=0;j<4;j++)vb[vn].p[i]+=st[0][sp[0]].v[j*4+i]*e[j];}
 {float a=m.v[0]*m.v[0]+m.v[1]*m.v[1]+m.v[2]*m.v[2],b=m.v[4]*m.v[4]+m.v[5]*m.v[5]+m.v[6]*m.v[6],c=m.v[8]*m.v[8]+m.v[9]*m.v[9]+m.v[10]*m.v[10];for(i=0;i<3;i++)vb[vn].n[i]=m.v[i]*nx/a+m.v[4+i]*ny/b+m.v[8+i]*nz/c;}
 memcpy(vb[vn].c,cr,16);vn++;if(prim==GL_QUADS&&vn==4){tri(0,1,2);tri(0,2,3);vn=0;}if(prim==GL_POINTS)vn=0;if(prim==GL_TRIANGLE_FAN&&vn==3){tri(0,1,2);vb[1]=vb[2];vn=2;}}
int sglOpen(void){return 1;} void sglShow(short w){}
/* poses: a line each: up squash jaw turn lean lookx looky lid hot */
int main(int c,char**v){int w=atoi(v[1]),h=atoi(v[2]),n=0,i,k,x,y;W=w*SS;H=h*SS;zb=malloc(W*H*4);cb=malloc(W*H*16);body_only=atoi(v[3]);body_begin();BODY b;memset(&b,0,sizeof b);
 while(scanf("%f %f %f %f %f %f %f %f %f",&b.up,&b.squash,&b.jaw,&b.turn,&b.lean,&b.look_x,&b.look_y,&b.lid,&b.hot)==9){char f[40];FILE*o;sp[0]=sp[1]=0;st[0][0]=st[1][0]=id();body_draw(&b,0,W,H);sprintf(f,"f%02d.rgba",n++);o=fopen(f,"wb");
  for(y=0;y<h;y++)for(x=0;x<w;x++){float s[4]={0};int X,Y;for(Y=0;Y<SS;Y++)for(X=0;X<SS;X++)for(i=0;i<4;i++)s[i]+=cb[((y*SS+Y)*W+x*SS+X)*4+i]*(i<3?cb[((y*SS+Y)*W+x*SS+X)*4+3]:1);for(i=0;i<3;i++)fputc(s[3]>0?(int)(255*s[i]/s[3]):0,o);fputc((int)(255*s[3]/(SS*SS)),o);}fclose(o);}
 return 0;}
