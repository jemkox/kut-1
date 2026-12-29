// rough 3D FDTD: 2.45 GHz arc antenna (IFA, shorted at one end) in the KUT-1 case. usage: fdtd file.vox arm(0/1/2) kind(0 IFA on case,1 dipole gap) lengthdeg
#include <cstdio>
#include <cstdlib>
#include <cmath>
#include <vector>
#include <cstdint>
using namespace std; const int NX=144,NY=144,NZ=119,Z0=-50; const double dx=.5e-3,dz=.35e-3,c0=299792458.,e0=8.854e-12,m0=1.2566e-6;
inline int I(int i,int j,int k){return (i*NY+j)*NZ+k;} typedef vector<float> V;
int main(int a,char**v){ int arm=atoi(v[2]),kind=atoi(v[3]); double a1d=atof(v[4]); int N=NX*NY*NZ; vector<uint8_t> m(N); FILE*f=fopen(v[1],"rb"); if(fread(m.data(),1,N,f)!=(size_t)N)return 1; fclose(f);
 if(arm) for(int i=0;i<NX;i++)for(int j=0;j<NY;j++)for(int k=0;k<NZ;k++){ double x=(i-NX/2+.5)*.5,z=(k+Z0+.5)*.35; double top=arm==1?-4.2:-7.2; if(z<top&&fabs(x)<60&&m[I(i,j,k)]==0) m[I(i,j,k)]=5; }  // skin 0.3 mm (worn) or 3 mm below the back
 double dt=.95/(c0*sqrt(2/dx/dx+1/dz/dz)); double f0=2.45e9,w=2*M_PI*f0; double er[6]={1,3.2,10,1,1,38},sg[6]={0,.0014,0,0,0,1.75},Rs[6]={0,0,0,.129,.02,0};
 V E[3],H[3],A[3],B[3],S[3]; vector<uint8_t> cl[3]; for(int q=0;q<3;q++){E[q].assign(N,0);H[q].assign(N,0);A[q].assign(N,0);B[q].assign(N,0);S[q].assign(N,0);cl[q].assign(N,0);}
 // antenna: sheet edges on grid plane z=-0.70 (k index of plane = -2-Z0)
 int kp=-2-Z0; const double RT=20.1; auto onarc=[&](double x,double y){double r=hypot(x,y),t=atan2(y,x)*180/M_PI; return (r>16.7&&r<19.7&&t>108&&t<a1d)||(kind==0&&r>=19.6&&r<RT+.3&&((t>108&&t<111)||(t>116&&t<118.2)));};
 for(int q=0;q<3;q++)for(int i=1;i<NX;i++)for(int j=1;j<NY;j++)for(int k=1;k<NZ;k++){ int n=I(i,j,k); int o[4]; if(q==0){o[0]=n;o[1]=I(i,j-1,k);o[2]=I(i,j,k-1);o[3]=I(i,j-1,k-1);} else if(q==1){o[0]=n;o[1]=I(i-1,j,k);o[2]=I(i,j,k-1);o[3]=I(i-1,j,k-1);} else {o[0]=n;o[1]=I(i-1,j,k);o[2]=I(i,j-1,k);o[3]=I(i-1,j-1,k);}
  int nm=0,mt=0;double e=0,s=0;for(int u=0;u<4;u++){int c=m[o[u]];if(c==3||c==4){nm++;mt=c;}else{e+=er[c]/4;s+=sg[c]/4;}}
  double x=(i-NX/2+(q==0?.5:0))*.5,y=(j-NY/2+(q==1?.5:0))*.5; bool sheet=(q<2&&k==kp&&onarc(x,y));
  if(nm==4){A[q][n]=0;B[q][n]=0;cl[q][n]=9;continue;}
  if(nm||sheet){ double R=sheet?.0135:Rs[mt]; s=1/(R*.4e-3); e=1; cl[q][n]=sheet?3:4;} else {e=max(e,1.); cl[q][n]=s>.1?1:(s>0?2:0);}
  S[q][n]=s; double k1=s*dt/(2*e*e0); if(k1>1){double al=exp(-min(80.,2*k1));A[q][n]=al;B[q][n]=(1-al)/s;} else {A[q][n]=(1-k1)/(1+k1);B[q][n]=dt/(e*e0)/(1+k1);} }
 auto cellat=[&](double r,double td,int&i,int&j){double t=td*M_PI/180;i=(int)lround(r*cos(t)/.5)+NX/2;j=(int)lround(r*sin(t)/.5)+NY/2;};
 int fi,fj; double Rp=50; vector<int> feed; // feed column from sheet plane up to case metal at z=0 (2 cells)
 if(kind==0){ cellat(RT,117,fi,fj); int si,sj; for(double tt=108.6;tt<111;tt+=1.2){cellat(RT,tt,si,sj); for(int k=kp;k<-Z0;k++){int n=I(si,sj,k);A[2][n]=0;B[2][n]=0;cl[2][n]=9;}} for(int k=kp;k<-Z0;k++)feed.push_back(I(fi,fj,k)); }
 else { double mid=(108+a1d)/2; cellat(18.2,mid,fi,fj); // gap: remove a strip of sheet and feed across it along the arc (y-ish or x-ish edges -> use x edges)
  for(int q=0;q<2;q++)for(int i=1;i<NX;i++)for(int j=1;j<NY;j++){int n=I(i,j,kp); if(cl[q][n]!=3)continue; double x=(i-NX/2+(q==0?.5:0))*.5; if(fabs(x-((fi-NX/2)*.5+.25))<.3){ if(q==0){A[0][n]=1;B[0][n]=dt/(2.1*e0);cl[0][n]=0;S[0][n]=0;} } if(q==1&&0)A[1][n]=0; }
  feed.push_back(I(fi,fj,kp)); }
 int fq=kind==0?2:0; double fl=kind==0?dz:dx,fa=kind==0?dx*dx:dx*dz; int nf=feed.size(); double rc=Rp/nf; double er_f=1.5; // resistive source spread over the feed cells
 for(int n:feed){double k1=fl/(rc*fa)*dt/(2*er_f*e0);A[fq][n]=(1-k1)/(1+k1);B[fq][n]=dt/(er_f*e0)/(1+k1);cl[fq][n]=0;S[fq][n]=0;}
 V Dr[3],Di[3];for(int q=0;q<3;q++){Dr[q].assign(N,0);Di[q].assign(N,0);} const int NF=61; vector<double> Vr(NF),Vi(NF),Ir(NF),Ii(NF); double cx=c0*dt/dx,cz=c0*dt/dz,mx=(cx-1)/(cx+1),mz=(cz-1)/(cz+1); V old[3]; int T=atoi(v[5]); double tau=.16e-9,t0=4.2*tau,pk=0,last=0;
 double hx=dt/m0/dx,hz=dt/m0/dz; const int sx=NY*NZ,sy=NZ;
 #pragma omp parallel
 for(int t=0;t<T;t++){
  #pragma omp for schedule(static)
  for(int i=0;i<NX-1;i++)for(int j=0;j<NY-1;j++){float*ex=&E[0][I(i,j,0)],*ey=&E[1][I(i,j,0)],*ez=&E[2][I(i,j,0)],*x=&H[0][I(i,j,0)],*y=&H[1][I(i,j,0)],*z=&H[2][I(i,j,0)]; float hX=hx,hZ=hz;
   #pragma omp simd
   for(int k=0;k<NZ-1;k++){x[k]+=hZ*(ey[k+1]-ey[k])-hX*(ez[k+sy]-ez[k]);y[k]+=hX*(ez[k+sx]-ez[k])-hZ*(ex[k+1]-ex[k]);z[k]+=hX*(ex[k+sy]-ex[k])-hX*(ey[k+sx]-ey[k]);}}
  #pragma omp single
  {for(int q=0;q<3;q++)old[q]=E[q];}
  #pragma omp for schedule(static)
  for(int i=1;i<NX-1;i++)for(int j=1;j<NY-1;j++){int n0=I(i,j,0);float*x=&H[0][n0],*y=&H[1][n0],*z=&H[2][n0];float X=1/dx,Z=1/dz;
   #pragma omp simd
   for(int k=1;k<NZ-1;k++){E[0][n0+k]=A[0][n0+k]*E[0][n0+k]+B[0][n0+k]*(X*(z[k]-z[k-sy])-Z*(y[k]-y[k-1]));E[1][n0+k]=A[1][n0+k]*E[1][n0+k]+B[1][n0+k]*(Z*(x[k]-x[k-1])-X*(z[k]-z[k-sx]));E[2][n0+k]=A[2][n0+k]*E[2][n0+k]+B[2][n0+k]*(X*(y[k]-y[k-sx])-X*(x[k]-x[k-sy]));}}
  #pragma omp single
  { double tt=t*dt,Vs=exp(-pow((tt-t0)/tau,2))*sin(w*(tt-t0)); double Vt=0; for(int n:feed){E[fq][n]+=B[fq][n]*(Vs/nf)/(rc*fa); Vt+=E[fq][n]*fl;} double It=(Vs-Vt)/Rp; // current into the antenna
    for(int u=0;u<NF;u++){double W=2*M_PI*(1.5e9+u*.035e9)*tt;Vr[u]+=Vt*cos(W);Vi[u]-=Vt*sin(W);Ir[u]+=It*cos(W);Ii[u]-=It*sin(W);} pk=max(pk,fabs(Vt)); if(t>T-400)last=max(last,fabs(Vt));
    // Mur first order on the outer box
    for(int q=0;q<3;q++){V&e=E[q],&o=old[q];
     for(int j=0;j<NY;j++)for(int k=0;k<NZ;k++){e[I(0,j,k)]=o[I(1,j,k)]+mx*(e[I(1,j,k)]-o[I(0,j,k)]);e[I(NX-1,j,k)]=o[I(NX-2,j,k)]+mx*(e[I(NX-2,j,k)]-o[I(NX-1,j,k)]);}
     for(int i=0;i<NX;i++)for(int k=0;k<NZ;k++){e[I(i,0,k)]=o[I(i,1,k)]+mx*(e[I(i,1,k)]-o[I(i,0,k)]);e[I(i,NY-1,k)]=o[I(i,NY-2,k)]+mx*(e[I(i,NY-2,k)]-o[I(i,NY-1,k)]);}
     for(int i=0;i<NX;i++)for(int j=0;j<NY;j++){e[I(i,j,0)]=o[I(i,j,1)]+mz*(e[I(i,j,1)]-o[I(i,j,0)]);e[I(i,j,NZ-1)]=o[I(i,j,NZ-2)]+mz*(e[I(i,j,NZ-2)]-o[I(i,j,NZ-1)]);} } }
  if(t%12==0){ float C=cos(w*t*dt)*12,Sg=-sin(w*t*dt)*12;
   #pragma omp for schedule(static)
   for(int n=0;n<N;n++)for(int q=0;q<3;q++){Dr[q][n]+=C*E[q][n];Di[q][n]+=Sg*E[q][n];} } }
 double P[10]={0};for(int q=0;q<3;q++)for(int n=0;n<N;n++){double p=.5*S[q][n]*(Dr[q][n]*(double)Dr[q][n]+Di[q][n]*(double)Di[q][n])*dx*dx*dz;P[cl[q][n]]+=p;}
 int u0=lround((2.45-1.5)/.035);double Pin=.5*(Vr[u0]*Ir[u0]+Vi[u0]*Ii[u0]);
 auto Zz=[&](int u,double&r,double&x){double d=Ir[u]*Ir[u]+Ii[u]*Ii[u];r=(Vr[u]*Ir[u]+Vi[u]*Ii[u])/d;x=(Vi[u]*Ir[u]-Vr[u]*Ii[u])/d;}; double r,x;Zz(u0,r,x);
 double lossA=P[3]+P[4]+P[2];double best=1e9;int ub=0;for(int u=0;u<NF;u++){double R,X;Zz(u,R,X);double g=((R-50)*(R-50)+X*X)/((R+50)*(R+50)+X*X);if(g<best){best=g;ub=u;}}
 double eff=1-(P[1]+lossA)/Pin; printf("%-9s arm %d kind %d len %.0f: Z(2.45)=%.1f%+.1fj  tissue %.0f%% metal+PEEK %.0f%% radiated %.1f%% (%.1f dB)  best match %.2f GHz (%.1f dB)  ringdown %.0e\n",v[1],arm,kind,a1d,r,x,100*P[1]/Pin,100*lossA/Pin,100*eff,10*log10(max(eff,1e-9)),1.5+ub*.035,10*log10(best),last/pk); }
