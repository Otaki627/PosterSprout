// Geodesic distance (Dijkstra, 16-neighbour) on a cost grid.
// 測地線距離（ダイクストラ法・16近傍）: 不透明セルはコスト1、透明セルはコスト6
using System; using System.IO; using System.Drawing; using System.Drawing.Imaging; using System.Runtime.InteropServices;
public static class Geodesic {
  // PNG -> raw RGBA bytes (System.Drawing) / PNG を RGBA の生データに書き出す
  public static string DumpRGBA(string png, string outRaw){
    using(var bmp=new Bitmap(png)){
      var bd=bmp.LockBits(new Rectangle(0,0,bmp.Width,bmp.Height),ImageLockMode.ReadOnly,PixelFormat.Format32bppArgb);
      int n=bd.Stride*bmp.Height; var buf=new byte[n]; Marshal.Copy(bd.Scan0,buf,0,n); bmp.UnlockBits(bd);
      for(int i=0;i<n;i+=4){ byte b=buf[i]; buf[i]=buf[i+2]; buf[i+2]=b; }
      File.WriteAllBytes(outRaw,buf); return bmp.Width+"x"+bmp.Height;
    }
  }
  // cost: float32 per cell multiplier; seeds: list of (idx, initialDist)
  public static string Run(string costPath, int W, int H, double cellCm, double sx, double sy, double seedR, string outDist, string outParent){
    byte[] cb=File.ReadAllBytes(costPath); float[] c=new float[W*H]; Buffer.BlockCopy(cb,0,c,0,cb.Length);
    int N=W*H; float[] d=new float[N]; int[] par=new int[N]; bool[] done=new bool[N];
    for(int i=0;i<N;i++){d[i]=float.PositiveInfinity;par[i]=-1;}
    // heap
    int cap=1<<24; float[] hk=new float[cap]; int[] hv=new int[cap]; int hn=0;
    Action<float,int> push=null;
    push=(k,v)=>{ if(hn>=hk.Length){Array.Resize(ref hk,hk.Length*2);Array.Resize(ref hv,hv.Length*2);} int i=hn++; while(i>0){int p=(i-1)>>1; if(hk[p]<=k)break; hk[i]=hk[p];hv[i]=hv[p];i=p;} hk[i]=k;hv[i]=v; };
    // seeds: cells whose centre is within seedR cells of (sx,sy) (cell coords, centre of cell i at i)
    int ns=0;
    for(int y=(int)Math.Floor(sy-seedR);y<=(int)Math.Ceiling(sy+seedR);y++) for(int x=(int)Math.Floor(sx-seedR);x<=(int)Math.Ceiling(sx+seedR);x++){
      double r=Math.Sqrt((x-sx)*(x-sx)+(y-sy)*(y-sy)); if(r>seedR)continue; int i=y*W+x; float v=(float)(r*cellCm*c[i]); if(v<d[i]){d[i]=v;push(v,i);ns++;}
    }
    int[] dx={1,-1,0,0,1,1,-1,-1, 1,1,-1,-1,2,2,-2,-2};
    int[] dy={0,0,1,-1,1,-1,1,-1, 2,-2,2,-2,1,-1,1,-1};
    long pops=0;
    while(hn>0){
      float k=hk[0]; int v=hv[0];
      // pop
      hn--; if(hn>0){ float lk=hk[hn]; int lv=hv[hn]; int i=0; while(true){int l=2*i+1; if(l>=hn)break; int r=l+1; int m=(r<hn&&hk[r]<hk[l])?r:l; if(hk[m]>=lk)break; hk[i]=hk[m];hv[i]=hv[m];i=m;} hk[i]=lk;hv[i]=lv; }
      if(done[v])continue; done[v]=true; pops++;
      int vx=v%W, vy=v/W;
      for(int e=0;e<16;e++){
        int ux=vx+dx[e], uy=vy+dy[e]; if(ux<0||uy<0||ux>=W||uy>=H)continue; int u=uy*W+ux; if(done[u])continue;
        double len=Math.Sqrt(dx[e]*dx[e]+dy[e]*dy[e]); double cc;
        if(e<8) cc=0.5*(c[v]+c[u]);
        else { // knight move: average with the two cells it passes through
          int m1x,m1y,m2x,m2y;
          if(Math.Abs(dx[e])==2){ m1x=vx+dx[e]/2; m1y=vy; m2x=vx+dx[e]/2; m2y=uy; } else { m1x=vx; m1y=vy+dy[e]/2; m2x=ux; m2y=vy+dy[e]/2; }
          cc=0.25*(c[v]+c[u]+c[m1y*W+m1x]+c[m2y*W+m2x]);
        }
        float nd=(float)(k+len*cellCm*cc);
        if(nd<d[u]){d[u]=nd;par[u]=v;push(nd,u);}
      }
    }
    byte[] ob=new byte[N*4]; Buffer.BlockCopy(d,0,ob,0,ob.Length); File.WriteAllBytes(outDist,ob);
    byte[] pb=new byte[N*4]; Buffer.BlockCopy(par,0,pb,0,pb.Length); File.WriteAllBytes(outParent,pb);
    return "seeds "+ns+" pops "+pops;
  }
}
