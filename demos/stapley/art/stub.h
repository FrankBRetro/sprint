#include <math.h>
#include <stdio.h>
#include <string.h>
typedef unsigned short GLushort; typedef unsigned int GLenum,GLuint; typedef int GLint,GLsizei; typedef unsigned long GLbitfield; typedef float GLfloat; typedef double GLdouble; typedef unsigned char GLubyte,GLboolean;
enum{GL_COMPILE=1,GL_QUADS,GL_PROJECTION,GL_MODELVIEW,GL_COLOR_BUFFER_BIT=1,GL_DEPTH_BUFFER_BIT=2,GL_DEPTH_TEST=10,GL_NORMALIZE,GL_LIGHTING,GL_LIGHT0=20,GL_POSITION=30,GL_DIFFUSE,GL_SPECULAR,GL_LIGHT_MODEL_AMBIENT,GL_BLEND,GL_SRC_ALPHA,GL_ONE_MINUS_SRC_ALPHA,GL_FRONT_AND_BACK,GL_AMBIENT_AND_DIFFUSE,GL_SHININESS,GL_POINTS,GL_ONE,GL_LINES,GL_TRIANGLES,GL_TRIANGLE_FAN,GL_CULL_FACE};
int sglOpen(void);void sglShow(short);
void glBegin(GLenum);void glEnd(void);void glVertex3f(float,float,float);void glNormal3f(float,float,float);void glColor4f(float,float,float,float);
void glMatrixMode(GLenum);void glLoadIdentity(void);void glPushMatrix(void);void glPopMatrix(void);void glTranslatef(float,float,float);void glRotatef(float,float,float,float);void glScalef(float,float,float);
void glFrustum(double,double,double,double,double,double);void gluLookAt(double,double,double,double,double,double,double,double,double);
void glEnable(GLenum);void glDisable(GLenum);void glLightfv(GLenum,GLenum,const float*);void glLightModelfv(GLenum,const float*);void glMaterialf(GLenum,GLenum,float);void glMaterialfv(GLenum,GLenum,const float*);
void glBlendFunc(GLenum,GLenum);void glDepthMask(GLboolean);void glPointSize(float);void glClearColor(float,float,float,float);void glClear(GLbitfield);void glViewport(int,int,int,int);
GLuint glGenLists(int);void glNewList(GLuint,GLenum);void glEndList(void);void glCallList(GLuint);
