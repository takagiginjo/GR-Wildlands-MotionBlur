// Native camera reprojection transcribed from ps_00D4397A_1748.
// Preserve original inputs, constant-buffer offsets, depth channel and output alpha.
Texture2D<float4> Scene:register(t0);
Texture2D<float4> Depth:register(t1);
SamplerState NativeSampler:register(s10);
cbuffer Global:register(b1){float4 G[161];};
cbuffer Camera:register(b2){float4 C[43];};
cbuffer Previous:register(b5){float4 P[9];};
cbuffer Settings:register(b13){float Strength,Limit,Protection,Debug;float NativeScale,Unused0,Unused1,Unused2;};
float4 main(float4 pos:SV_Position,float2 uv:TEXCOORD0):SV_Target0{
 float d=Depth.SampleLevel(NativeSampler,float2(uv.x*G[160].x,uv.y),0).y;
 float alpha=saturate((d-.0001)*1111.111084);
 float4 center=Scene.SampleLevel(NativeSampler,uv,0);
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
 if(NativeScale>.5)motion*=P[8].y;
 if(Debug>.5)return float4(saturate(.5+motion*16),saturate(length(motion)*16),alpha);
 float2 delta=motion*Strength*(1-Protection*(center.a>.5?1:0));
 uint w,h;Scene.GetDimensions(w,h);float2 size=float2(w,h);
 float len=length(delta*size);delta*=min(1,Limit*h/max(len,1e-6));
 if(length(delta*size)<.5)return float4(center.rgb,alpha);
 float3 sum=center.rgb;float weightSum=1;
 // Stable, spatial-only jitter to break up long streak bands.
 float jitter=frac(52.9829189*frac(dot(floor(pos.xy),float2(.06711056,.00583715))));
 [loop]for(int i=0;i<32;i++){
  float2 q=uv+delta*((i+jitter)/32-.5);
  if(any(q<0)||any(q>1))continue;
  float4 tap=Scene.SampleLevel(NativeSampler,q,0);
  float weight=lerp(1,saturate(1-tap.a),Protection);
  sum+=tap.rgb*weight;weightSum+=weight;
 }
 return float4(sum/weightSum,alpha);
}
