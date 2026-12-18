// Native camera reprojection transcribed from ps_00D4397A_1748.
// Preserve original inputs, constant-buffer offsets, depth channel and output alpha.
Texture2D<float4> Scene:register(t0);
Texture2D<float4> Depth:register(t1);
Texture2D<float2> ObjectMotion:register(t12);
SamplerState NativeSampler:register(s10);
cbuffer Global:register(b1){float4 G[161];};
cbuffer Camera:register(b2){float4 C[43];};
cbuffer Previous:register(b5){float4 P[9];};
cbuffer Settings:register(b13){float Strength,Limit,Protection,Debug;float NativeScale,HasObject,Mode,ObjectGain;float ViewMode,YSign,TranslationGain,Unused;float Edge,DepthMode,Unused2,Unused3;float MotionReject,ThinRecovery,ZeroFallback,Foliage;};
float2 cameraAt(float2 uv,float d){
 float4 clip=float4(uv*float2(2,-2)+float2(-1,1),d,1);
 float denom=dot(clip,C[42]);
 float2 motion=0;
 if(abs(denom)>1e-8){
  float4 world=float4(float3(dot(clip,C[39]),dot(clip,C[40]),dot(clip,C[41]))/denom,1);
  float prevW=dot(world,P[3]);
  if(abs(prevW)>1e-8){
   float2 prev=float2(dot(world,P[0]),dot(world,P[1]))/prevW*float2(.5,-.5)+.5;
   if(all(isfinite(prev)))motion=prev-uv;
  }
 }
 return motion;
}
float4 visualize(float2 v,float a){return float4(saturate(.5+v*16),saturate(length(v)*16),a);}
float depthAt(float2 uv){float4 raw=Depth.SampleLevel(NativeSampler,float2(uv.x*G[160].x,uv.y),0);return DepthMode>.5?raw.y:raw.x;}
float2 nativeAt(float2 uv,float2 size){
 if(HasObject<.5)return 0;
 float2 v=ObjectMotion.Load(int3(clamp(int2(uv*size),int2(0,0),int2(size)-1),0))*.5*float2(1,YSign)*ObjectGain;
 return all(isfinite(v))?v:float2(0,0);
}
float2 selectedAt(float2 uv,float d,float a,float2 size,out float2 cam,out float2 obj){
 cam=cameraAt(uv,d);
 if(TranslationGain>1 && d>0){float2 farMotion=cameraAt(uv,0);cam=farMotion+(cam-farMotion)*TranslationGain;}
 obj=nativeAt(uv,size);
 float mag=length(obj*size);
 float2 motion=cam;
 if(HasObject>.5){
  if(Mode>.5&&Mode<1.5&&a>.5){
   // Weak native motion may be genuinely stationary or missing.
   float weak=1-smoothstep(.10,.75,mag);
   motion=lerp(obj,cam,ZeroFallback*weak);
  }else if(Mode>1.5&&Mode<2.5&&mag>.1)motion=obj;
  else if(Mode>2.5)motion=obj;
 }
 return motion;
}
float4 main(float4 pos:SV_Position,float2 uv:TEXCOORD0):SV_Target0{
 float d=depthAt(uv);
 float alpha=saturate((d-.0001)*1111.111084);
 float4 center=Scene.SampleLevel(NativeSampler,uv,0);
 uint w,h;Scene.GetDimensions(w,h);float2 size=float2(w,h);
 float2 cam,obj;
 float2 motion=selectedAt(uv,d,center.a,size,cam,obj);
 bool actor=center.a>.5;
 if(ViewMode>.5&&ViewMode<1.5)return visualize(cam,alpha);
 if(ViewMode>1.5&&ViewMode<2.5)return visualize(obj,alpha);
 if(ViewMode>2.5&&ViewMode<3.5)return visualize(motion,alpha);
 if(ViewMode>3.5&&ViewMode<4.5)return float4(center.aaa,alpha);
 if(ViewMode>5.5)return float4(saturate(log2(1+max(0,d)*1024)/10).xxx,alpha);
 if(ViewMode>4.5)return float4(HasObject>.5?float3(0,1,0):float3(1,0,0),alpha);
 // Detect thin world geometry by local depth discontinuities, not a material ID.
 // Opposite neighbours distinguish narrow silhouettes from a single broad edge.
 float thin=0;
 if(Foliage>0 && !actor){
  float2 px=1/size;
  float dl=depthAt(saturate(uv-float2(px.x,0)));
  float dr=depthAt(saturate(uv+float2(px.x,0)));
  float du=depthAt(saturate(uv-float2(0,px.y)));
  float db=depthAt(saturate(uv+float2(0,px.y)));
  float4 gaps=abs(float4(dl,dr,du,db)-d)/max(.0001,max(abs(float4(dl,dr,du,db)),abs(d)));
  float4 e=smoothstep(.12,.65,gaps);
  thin=max(min(e.x,e.y),min(e.z,e.w));
 }
 float2 unscaledMotion=motion;
 if(NativeScale>.5)motion*=P[8].y;
 float2 delta=motion*Strength*(1-Protection*(actor?1:0));
 float len=length(delta*size);delta*=min(1,Limit*h/max(len,1e-6));
 if(length(delta*size)<.5)return float4(center.rgb,alpha);
 float3 sum=center.rgb;float weightSum=1;
 // Stable, spatial-only jitter to break up long streak bands.
 float jitter=frac(52.9829189*frac(dot(floor(pos.xy),float2(.06711056,.00583715))));
 [loop]for(int i=0;i<16;i++){
  float shutterT=(i+jitter)/16-.5;
  float2 q=uv+delta*shutterT;
  if(any(q<0)||any(q>1))continue;
  float4 tap=Scene.SampleLevel(NativeSampler,q,0);
  float weight=lerp(1,saturate(1-tap.a),Protection);
  if(Edge>0||MotionReject>0){
   float tz=depthAt(q);
   float boundary=smoothstep(.15,.8,abs(tap.a-center.a));
   float dz=abs(tz-d)/max(.0001,max(abs(tz),abs(d)));
   float depthEdge=smoothstep(.10,.65,dz);
   float2 tc,to;
   float2 tm=selectedAt(q,tz,tap.a,size,tc,to);
   float mismatch=length((tm-unscaledMotion)*size)/max(1,max(length(tm*size),length(unscaledMotion*size)));
   float mvEdge=smoothstep(.3,1.0,mismatch);
   // Relax depth rejection for compatible non-actor geometry.
   float compatible=1-smoothstep(.15,.5,mismatch);
   float recover=ThinRecovery*compatible*(1-boundary)*(1-Foliage*thin);
   if(actor||tap.a>.5)recover=0;
   float surfaceEdge=max(boundary,depthEdge*(1-.75*recover));
   float reject=max(Edge*surfaceEdge,MotionReject*mvEdge);
   weight*=max(.05,(1-reject)*(1-reject));
   float t=shutterT;
   weight*=lerp(1,.65+.35*cos(3.14159265*t),reject);
   // Local refinement: favour same-depth samples and reduce bilinear
   // foreground/background mixing only at detected thin silhouettes.
   // Mild protection for broader tree silhouettes, in addition to narrow leaves.
   // Only cross-depth, non-actor taps are affected. Foliage=0 disables it.
   float silhouette=.18*smoothstep(.25,.8,dz);
   float refine=Foliage*max(thin,silhouette)*(1-boundary)*depthEdge;
   if(!actor&&tap.a<=.5&&refine>0){
    int2 pixel=clamp(int2(q*size),int2(0,0),int2(size)-1);
    float4 nearest=Scene.Load(int3(pixel,0));
    tap.rgb=lerp(tap.rgb,nearest.rgb,refine);
    weight*=lerp(1,.35,refine);
   }
  }
  float tzAdaptive=depthAt(q);float2 ac,ao;
  float2 am=selectedAt(q,tzAdaptive,tap.a,size,ac,ao);
  if(all(isfinite(am))&&all(isfinite(unscaledMotion))){float tol=1.5+.20*max(length(am*size),length(unscaledMotion*size));weight*=1-smoothstep(tol,3*tol,length((am-unscaledMotion)*size));}
  weight*=1-.9*abs(shutterT);
  sum+=tap.rgb*weight;weightSum+=weight;
 }
 return float4(sum/weightSum,alpha);
}
