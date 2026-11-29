Texture2D<float4> Scene:register(t0);
Texture2D<float2> Velocity:register(t1);
Texture2D<float> Depth:register(t2);
RWTexture2D<float4> Output:register(u0);
SamplerState LinearClamp:register(s0);
cbuffer Params:register(b0){float Strength,Limit,Rejection,Debug;float Sky,MatrixValid,Diagnostic,Unused1;};
cbuffer Native:register(b1){float4 C[19];};
float2 nativeUV(float2 uv){return MatrixValid>.5?(uv*C[11].zw-C[12].xy)*C[11].xy:uv;}
float2 motionAt(float2 uv){
 float2 q=Sky>.5?nativeUV(uv):uv;
 float d=Depth.SampleLevel(LinearClamp,q,0);
 if(d<=0){
  if(Sky<.5)return 0;
  float4 p=float4(uv*float2(2,-2)+float2(-1,1),d,1);
  float den=dot(p,C[16]);if(abs(den)<1e-6)return 0;
  float2 prev=float2(dot(p,C[13]),dot(p,C[14]))/den*float2(.5,-.5)+.5;
  return all(isfinite(prev))?prev-uv:float2(0,0);
 }
 float2 v=Velocity.SampleLevel(LinearClamp,q,0)*.5;
 return all(isfinite(v))?v:float2(0,0);
}
[numthreads(8,8,1)]
void main(uint3 id:SV_DispatchThreadID){
 uint w,h;Scene.GetDimensions(w,h);if(id.x>=w||id.y>=h)return;
 float2 size=float2(w,h),uv=(float2(id.xy)+.5)/size;
 float4 center=Scene.Load(int3(id.xy,0));
 if(Diagnostic>.5&&Diagnostic<1.5){Output[id.xy]=float4(1,0,1,center.a);return;}
 if(Diagnostic>1.5&&Diagnostic<2.5){float2 raw=Velocity.Load(int3(id.xy,0));Output[id.xy]=float4(saturate(.5+raw*16),saturate(length(raw)*16),center.a);return;}
 float2 motion=Diagnostic>2.5?float2(.05,0):motionAt(uv);
 if(Debug>.5){Output[id.xy]=float4(saturate(.5+motion*32),saturate(length(motion)*32),center.a);return;}
 float2 delta=motion*Strength;float len=length(delta*size);delta*=min(1,Limit*h/max(len,1e-5));
 if(length(delta*size)<.5){Output[id.xy]=center;return;}
 float3 sum=0;float total=0;
 [loop]for(int i=0;i<32;i++){
 float2 tap=uv+delta*((i+.5)/32-.5);if(any(tap<0)||any(tap>1))continue;
 float weight=1;
 if(Rejection>0){float2 mv=motionAt(tap);float edge=smoothstep(.25,.9,length(mv-motion)/max(.0003,max(length(mv),length(motion))));weight=lerp(1,max(.02,(1-edge)*(1-edge)),Rejection);}
 sum+=Scene.SampleLevel(LinearClamp,tap,0).rgb*weight;total+=weight;}
 Output[id.xy]=float4(total>0?sum/total:center.rgb,center.a);
}