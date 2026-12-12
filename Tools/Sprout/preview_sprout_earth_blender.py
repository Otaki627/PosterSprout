# -*- coding: utf-8 -*-
# =============================================================================
# preview_sprout_earth_blender.py
# 日本語: M_SproutEarth の計算 (海のワイプ・陸の成長・陸の隆起) を Blender で再現して、
#         本物の地球メッシュ(FBX)で 8 コマの確認画像 contact_sheet_3d.png を作ります。UE のアセットは触りません。
#         コマ = (SproutOcean, SproutLand, SproutLandRise):
#         上段 (0,0,0) (0.5,0,0) (1,0,0) (1,0,1) / 下段 (1,0.5,1) (1,1,1)=元の地球 (1,0.5,0.5) (0.75,1,1)
# English: Re-implements the M_SproutEarth HLSL as an OSL shader in Cycles and renders an 8-tile sheet.
#   blender.exe -b --factory-startup -P preview_sprout_earth_blender.py
#   Output folder: env SPROUT_PREVIEW_OUT (default %TEMP%/sprout_earth_preview/)
# =============================================================================
import bpy, numpy as np, os, math
import tempfile
S=os.environ.get("SPROUT_PREVIEW_OUT", os.path.join(tempfile.gettempdir(), "sprout_earth_preview")).replace(chr(92),"/").rstrip("/")+"/"; os.makedirs(S, exist_ok=True)
TEX="C:/Users/Otaki445/Desktop/Blender/UE_Export_Colored/Textures/T_EarthRound_Mic_BaseColor.png"  # source PNG of the UE texture T_EarthRound_Mic_BaseColor
bpy.ops.wm.read_factory_settings(use_empty=True)
bpy.ops.import_scene.fbx(filepath="C:/Users/Otaki445/Desktop/Blender/UE_Export_Colored/SM_EarthRound_Mic.fbx")
ob=[o for o in bpy.data.objects if o.type=='MESH'][0]; me=ob.data
OSL=r'''
float hashv(float b){ float s = sin(b) * 43758.5453; return s - floor(s); }
shader sprout(color Color=0, point Pos=0, float Ocean=1, float Land=1, float WipeSoft=0.15, float LandSoft=0.12,
  float Gain=6, float GrowMin=100, float GrowMax=120, float NoiseScale=3, float NoiseAmt=0.35,
  vector WipeDir=vector(0,0,1), color White=color(0.93,0.93,0.95), color Hidden=color(0.046,0.231,0.703),
  output color Out=0)
{
  float cr=Color[0], cg=Color[1], cb=Color[2];
  float lm = clamp((cg - max(cr, cb)) * Gain, 0, 1);
  vector d = Pos - vector(0,0,115.75);
  float r = length(d); vector p = d / max(r, 1e-4);
  vector wd = normalize(WipeDir);
  float ws = max(WipeSoft, 1e-3);
  float T = mix(1.0 + ws + 0.01, -1.0 - ws - 0.01, clamp(Ocean,0,1));
  float om = smoothstep(T - ws, T + ws, dot(p, wd));
  float n = 0; float amp = 0.5; vector q = p * NoiseScale + 17.0;
  for (int o = 0; o < 2; o++) {
    vector i0 = floor(q); vector f = q - i0; vector u = f*f*(3.0-2.0*f);
    float b = dot(i0, vector(127.1, 311.7, 74.7));
    float a0=hashv(b), a1=hashv(b+127.1), a2=hashv(b+311.7), a3=hashv(b+438.8);
    float c0=hashv(b+74.7), c1=hashv(b+74.7+127.1), c2=hashv(b+74.7+311.7), c3=hashv(b+74.7+438.8);
    float z0=mix(a0,c0,u[2]), z1=mix(a1,c1,u[2]), z2=mix(a2,c2,u[2]), z3=mix(a3,c3,u[2]);
    float y0=mix(z0,z2,u[1]), y1=mix(z1,z3,u[1]);
    n += amp * mix(y0, y1, u[0]); amp *= 0.5; q = q * 2.03 + 5.1;
  }
  n = clamp(n / 0.75, 0, 1);
  float h = clamp((r - GrowMin) / max(GrowMax - GrowMin, 1e-3), 0, 1);
  float g = clamp(mix(h, n, NoiseAmt), 0, 1);
  float ls = max(LandSoft, 1e-3);
  float TL = mix(1.0 + ls + 0.01, -ls - 0.01, clamp(Land,0,1));
  float show = smoothstep(TL - ls, TL + ls, g);
  color col = mix(Color, Hidden, lm * (1.0 - show));
  Out = mix(White, col, om);
}
'''
txt=bpy.data.texts.new("sprout.osl"); txt.write(OSL)
sc=bpy.context.scene
sc.render.engine='CYCLES'; sc.cycles.device='CPU'; sc.cycles.shading_system=True
sc.cycles.samples=24; sc.cycles.use_denoising=False
sc.render.resolution_x=420; sc.render.resolution_y=420
sc.view_settings.view_transform='Standard'
mat=bpy.data.materials.new("SproutPreview"); mat.use_nodes=True
nt=mat.node_tree; bsdf=next(n for n in nt.nodes if n.type=='BSDF_PRINCIPLED')
img=nt.nodes.new('ShaderNodeTexImage'); img.image=bpy.data.images.load(TEX); img.image.colorspace_settings.name='sRGB'
tc=nt.nodes.new('ShaderNodeTexCoord')
vm=nt.nodes.new('ShaderNodeVectorMath'); vm.operation='SCALE'; vm.inputs['Scale'].default_value=100.0
script=nt.nodes.new('ShaderNodeScript'); script.mode='INTERNAL'; script.script=txt
script.update() if hasattr(script,'update') else None
nt.links.new(tc.outputs['Object'], vm.inputs[0])
print("script inputs", [i.name for i in script.inputs])
nt.links.new(img.outputs['Color'], script.inputs['Color'])
nt.links.new(vm.outputs['Vector'], script.inputs['Pos'])
nt.links.new(script.outputs['Out'], bsdf.inputs['Base Color'])
bsdf.inputs['Roughness'].default_value=0.6
me.materials.clear(); me.materials.append(mat)
# undeformed positions + per-vertex mip4 land mask (same as the vertex shader)
n=len(me.vertices); co0=np.empty(n*3,np.float32); me.vertices.foreach_get("co",co0); co0=co0.reshape(-1,3)
I=bpy.data.images.load(TEX); w,h=I.size; a=np.empty(w*h*4,np.float32); I.pixels.foreach_get(a); a=a.reshape(h,w,4)[...,:3]
lin=np.where(a<=0.04045,a/12.92,((a+0.055)/1.055)**2.4)
m4=lin.reshape(h//16,16,w//16,16,3).mean((1,3)); vm4=np.clip((m4[...,1]-np.maximum(m4[...,0],m4[...,2]))*20,0,1)
nl=len(me.loops); luv=np.empty(nl*2,np.float32); me.uv_layers.active.data.foreach_get("uv",luv); luv=luv.reshape(-1,2)
lv=np.empty(nl,np.int32); me.loops.foreach_get("vertex_index",lv)
H4=vm4.shape[0]; px=np.clip((luv[:,0]*H4).astype(int),0,H4-1); py=np.clip((luv[:,1]*H4).astype(int),0,H4-1)
lm=vm4[py,px]; vs=np.zeros(n); vc=np.zeros(n); np.add.at(vs,lv,lm); np.add.at(vc,lv,1); vmask=vs/np.maximum(vc,1)
ctr=np.array([0,0,1.1575]); dd=co0-ctr; dirs=dd/np.linalg.norm(dd,axis=1,keepdims=True)
def set_rise(rise, depth_cm=20.0):
    co=co0 - dirs*(depth_cm/100.0)*(1-rise)*vmask[:,None]
    me.vertices.foreach_set("co",co.astype(np.float32).ravel()); me.update()
# camera / lights
cam=bpy.data.cameras.new("cam"); cam.lens=50; co_=bpy.data.objects.new("cam",cam); sc.collection.objects.link(co_); sc.camera=co_
import mathutils
co_.location=(0,-6.2,2.6); 
direction=mathutils.Vector((0,0,1.1575))-co_.location; co_.rotation_euler=direction.to_track_quat('-Z','Y').to_euler()
sun=bpy.data.lights.new("sun",'SUN'); sun.energy=3.5; so=bpy.data.objects.new("sun",sun); sc.collection.objects.link(so); so.rotation_euler=(math.radians(50),0,math.radians(-30))
world=bpy.data.worlds.new("w"); sc.world=world; world.use_nodes=True
bg=next(n for n in world.node_tree.nodes if n.type=='BACKGROUND'); bg.inputs[0].default_value=(0.35,0.35,0.38,1); bg.inputs[1].default_value=1.0
cases=[(0,0,0),(0.5,0,0),(1,0,0),(1,0,1),(1,0.5,1),(1,1,1),(1,0.5,0.5),(0.75,1,1)]
tiles=[]
for (O,L,R) in cases:
    script.inputs['Ocean'].default_value=O; script.inputs['Land'].default_value=L
    set_rise(R)
    fp=S+"tile_%g_%g_%g.png"%(O,L,R); sc.render.filepath=fp
    bpy.ops.render.render(write_still=True)
    im=bpy.data.images.load(fp); W,Hh=im.size; px_=np.empty(W*Hh*4,np.float32); im.pixels.foreach_get(px_); tiles.append(px_.reshape(Hh,W,4))
    print("rendered",O,L,R)
# contact sheet 4x2
Hh,W=tiles[0].shape[:2]; sheet=np.ones((Hh*2,W*4,4),np.float32)
for i,t in enumerate(tiles):
    r_,c_=divmod(i,4); sheet[(1-r_)*Hh:(2-r_)*Hh, c_*W:(c_+1)*W]=t
out=bpy.data.images.new("sheet",W*4,Hh*2,alpha=True); out.pixels.foreach_set(sheet.ravel())
out.filepath_raw=S+"contact_sheet_3d.png"; out.file_format='PNG'; out.save()
print("CASES",cases)
