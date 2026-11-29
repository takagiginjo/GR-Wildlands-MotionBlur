#include <windows.h>
#include <d3d11_1.h>
#include <wrl/client.h>
#include <imgui.h>
#include <include/reshade.hpp>
#include <mutex>
#include <unordered_set>
#include <cstdio>
#include <cwchar>
#include <cstdint>
#include <cstring>
#include "blur.h"
using Microsoft::WRL::ComPtr;
using namespace reshade::api;
using E=reshade::addon_event;
extern "C" __declspec(dllexport) const char* NAME="Wildlands Vector Motion Blur";
extern "C" __declspec(dllexport) const char* DESCRIPTION="32-sample hybrid camera and object motion blur for Ghost Recon Wildlands";
namespace {
std::mutex mu;
thread_local bool internal=false;
std::unordered_set<uint64_t> targets,temporal;
ComPtr<ID3D11ShaderResourceView> velocity;
ComPtr<ID3D11Texture2D> velocity_copy;
ComPtr<ID3D11ShaderResourceView> velocity_copy_srv;
ComPtr<ID3D11Device> copy_device;
int edge=35;
constexpr int depth_mode=0;
int motion_rejection=30,thin_recovery=60,zero_fallback=35;
int foliage=65;
unsigned copy_fail=0;
ComPtr<ID3D11Device> velocity_device;
unsigned frame=0,velocity_frame=~0u,captures=0,hybrid_passes=0,missing=0;
constexpr int mode=1,view_mode=0,translation_gain=100;
constexpr bool invert_y=false,debug=false,native_scale=false;
int object_gain=100;
bool enabled=true;
int intensity=100,limit=300;
constexpr int protection=0;
unsigned matches=0,passes=0,skips=0;
FILE* g_log=nullptr;
ComPtr<ID3D11Device> owner;
ComPtr<ID3D11PixelShader> replacement;
ComPtr<ID3D11Buffer> settings;
void reset(){settings.Reset();replacement.Reset();owner.Reset();}
uint32_t crc(const void* p,size_t n){uint32_t c=~0u;auto b=static_cast<const unsigned char*>(p);for(size_t i=0;i<n;i++){c^=b[i];for(int j=0;j<8;j++)c=(c>>1)^(0xedb88320u&(0u-(c&1)));}return ~c;}
void init(device* d,pipeline_layout,uint32_t n,const pipeline_subobject* objects,pipeline p){
 if(internal||d->get_api()!=device_api::d3d11)return;
 for(uint32_t i=0;i<n;i++)if(objects[i].type==pipeline_subobject_type::pixel_shader&&objects[i].count&&objects[i].data){
 auto s=static_cast<const shader_desc*>(objects[i].data);if(s->code&&s->code_size==4164&&crc(s->code,s->code_size)==0xB7909055){std::scoped_lock l(mu);temporal.insert(p.handle);}if(s->code&&s->code_size==1748&&crc(s->code,s->code_size)==0x00D4397A){std::scoped_lock l(mu);targets.insert(p.handle);if(g_log){fprintf(g_log,"Native camera blur detected\n");fflush(g_log);}}}
}
void destroy(device*,pipeline p){if(internal)return;std::scoped_lock l(mu);targets.erase(p.handle);temporal.erase(p.handle);}
bool ensure(ID3D11Device* d){
 if(owner.Get()==d&&replacement&&settings)return true;
 reset();owner=d;
 D3D11_BUFFER_DESC bd{};bd.ByteWidth=80;bd.Usage=D3D11_USAGE_DYNAMIC;bd.BindFlags=D3D11_BIND_CONSTANT_BUFFER;bd.CPUAccessFlags=D3D11_CPU_ACCESS_WRITE;
 if(FAILED(d->CreatePixelShader(blur_ps,sizeof(blur_ps),nullptr,replacement.GetAddressOf()))||FAILED(d->CreateBuffer(&bd,nullptr,settings.GetAddressOf()))){reset();return false;}return true;
}
template<class T> bool draw(command_list* cmd,T issue){
 if(internal||cmd->get_device()->get_api()!=device_api::d3d11)return false;
 auto ctx=reinterpret_cast<ID3D11DeviceContext*>(cmd->get_native());if(!ctx||ctx->GetType()!=D3D11_DEVICE_CONTEXT_IMMEDIATE)return false;
 ComPtr<ID3D11PixelShader> ps;ctx->PSGetShader(ps.GetAddressOf(),nullptr,nullptr);
 std::scoped_lock l(mu);if(!ps)return false;
 auto key=reinterpret_cast<uintptr_t>(ps.Get());
 if(temporal.count(key)){
  ComPtr<ID3D11ShaderResourceView> v;ctx->PSGetShaderResources(5,1,v.GetAddressOf());
  if(v){D3D11_SHADER_RESOURCE_VIEW_DESC sv{};v->GetDesc(&sv);if(sv.ViewDimension==D3D11_SRV_DIMENSION_TEXTURE2D&&sv.Format==DXGI_FORMAT_R16G16_FLOAT&&sv.Texture2D.MostDetailedMip==0){ComPtr<ID3D11Resource> res;v->GetResource(res.GetAddressOf());ComPtr<ID3D11Texture2D> src;ComPtr<ID3D11Device> dev;ctx->GetDevice(dev.GetAddressOf());
 if(res&&SUCCEEDED(res.As(&src))){D3D11_TEXTURE2D_DESC td{},od{};src->GetDesc(&td);if(velocity_copy)velocity_copy->GetDesc(&od);
 if(td.Format==DXGI_FORMAT_R16G16_FLOAT&&td.ArraySize==1&&td.MipLevels==1&&td.SampleDesc.Count==1){internal=true;
 if(!velocity_copy||!velocity_copy_srv||copy_device.Get()!=dev.Get()||od.Width!=td.Width||od.Height!=td.Height){velocity_copy_srv.Reset();velocity_copy.Reset();copy_device.Reset();td.BindFlags=D3D11_BIND_SHADER_RESOURCE;td.Usage=D3D11_USAGE_DEFAULT;td.CPUAccessFlags=td.MiscFlags=0;
 if(SUCCEEDED(dev->CreateTexture2D(&td,nullptr,velocity_copy.GetAddressOf()))&&SUCCEEDED(dev->CreateShaderResourceView(velocity_copy.Get(),nullptr,velocity_copy_srv.GetAddressOf())))copy_device=dev;}
 if(velocity_copy_srv&&copy_device.Get()==dev.Get()){ctx->CopyResource(velocity_copy.Get(),src.Get());velocity=velocity_copy_srv;velocity_device=dev;velocity_frame=frame;++captures;}else ++copy_fail;internal=false;}}}}
  return false;
 }
 if(!targets.count(key))return false;
 ++matches;if(!enabled)return false;
 ComPtr<ID3D11Buffer> cb1,cb2,cb5,old;ctx->PSGetConstantBuffers(1,1,cb1.GetAddressOf());ctx->PSGetConstantBuffers(2,1,cb2.GetAddressOf());ctx->PSGetConstantBuffers(5,1,cb5.GetAddressOf());ctx->PSGetConstantBuffers(13,1,old.GetAddressOf());
 if(!cb1||!cb2||!cb5){++skips;return false;}
 ComPtr<ID3D11ShaderResourceView> color,depth;ctx->PSGetShaderResources(0,1,color.GetAddressOf());ctx->PSGetShaderResources(1,1,depth.GetAddressOf());
 if(!color||!depth){++skips;return false;}
 ComPtr<ID3D11Device> dev;ctx->GetDevice(dev.GetAddressOf());internal=true;
 if(!ensure(dev.Get())){internal=false;++skips;return false;}
 bool valid=false;
 if(velocity&&velocity_frame==frame&&velocity_device.Get()==dev.Get()){
  ComPtr<ID3D11Resource> vr,cr;velocity->GetResource(vr.GetAddressOf());color->GetResource(cr.GetAddressOf());ComPtr<ID3D11Texture2D> vt,ct;
  if(vr&&cr&&SUCCEEDED(vr.As(&vt))&&SUCCEEDED(cr.As(&ct))){D3D11_TEXTURE2D_DESC a{},b{};vt->GetDesc(&a);ct->GetDesc(&b);valid=a.Width==b.Width&&a.Height==b.Height&&a.SampleDesc.Count==1&&a.ArraySize==1;}
 }
 if(valid)++hybrid_passes;else ++missing;
 float params[20]={intensity*.01f,limit*.0001f,protection*.01f,debug?1.f:0.f,native_scale?1.f:0.f,valid?1.f:0.f,float(mode),object_gain*.01f,float(view_mode),invert_y?-1.f:1.f,translation_gain*.01f,0,edge*.01f,float(depth_mode),0,0,motion_rejection*.01f,thin_recovery*.01f,zero_fallback*.01f,foliage*.01f};
 D3D11_MAPPED_SUBRESOURCE m{};if(FAILED(ctx->Map(settings.Get(),0,D3D11_MAP_WRITE_DISCARD,0,&m))){internal=false;++skips;return false;}
 memcpy(m.pData,params,sizeof(params));ctx->Unmap(settings.Get(),0);
 ComPtr<ID3D11ShaderResourceView> old_velocity;ctx->PSGetShaderResources(12,1,old_velocity.GetAddressOf());
 ID3D11ShaderResourceView* input=valid?velocity.Get():nullptr;ctx->PSSetShaderResources(12,1,&input);
 ComPtr<ID3D11DeviceContext1> ctx1;ctx->QueryInterface(IID_PPV_ARGS(ctx1.GetAddressOf()));UINT first=0,num=0;if(ctx1){old.Reset();ctx1->PSGetConstantBuffers1(13,1,old.GetAddressOf(),&first,&num);}
 ID3D11Buffer* b=settings.Get();ctx->PSSetConstantBuffers(13,1,&b);ctx->PSSetShader(replacement.Get(),nullptr,0);
 issue(ctx);
 ctx->PSSetShader(ps.Get(),nullptr,0);b=old.Get();if(ctx1&&b)ctx1->PSSetConstantBuffers1(13,1,&b,&first,&num);else ctx->PSSetConstantBuffers(13,1,&b);input=old_velocity.Get();ctx->PSSetShaderResources(12,1,&input);internal=false;
 if(++passes==1||passes%300==0){if(g_log){fprintf(g_log,"native replacements=%u matches=%u skips=%u intensity=%d limit=%d protection=%d debug=%d nativeScale=%d captures=%u hybrid=%u missing=%u mode=%d edge=%d reject=%d thin=%d fallback=%d depth=%d copyFail=%u\n",passes,matches,skips,intensity,limit,protection,debug,native_scale,captures,hybrid_passes,missing,mode,edge,motion_rejection,thin_recovery,zero_fallback,depth_mode,copy_fail);fflush(g_log);}}
 return true;
}
bool direct(command_list* c,uint32_t v,uint32_t n,uint32_t f,uint32_t i){if(v==~0u)return false;return draw(c,[&](ID3D11DeviceContext* x){x->DrawInstanced(v,n,f,i);});}
bool indexed(command_list* c,uint32_t v,uint32_t n,uint32_t f,int32_t b,uint32_t i){return draw(c,[&](ID3D11DeviceContext* x){x->DrawIndexedInstanced(v,n,f,b,i);});}
void present(effect_runtime*){std::scoped_lock l(mu);++frame;velocity.Reset();velocity_device.Reset();velocity_frame=~0u;}
// Live controls are saved in ReShade.ini; defaults match the tested hybrid.
constexpr const char* section="WildlandsVectorMotionBlur";
void load_settings(){
 int on=1;
 reshade::get_config_value(nullptr,section,"Enabled",on);enabled=on!=0;
 auto load=[](const char* key,int& value,int lo,int hi){reshade::get_config_value(nullptr,section,key,value);value=value<lo?lo:(value>hi?hi:value);};
 load("Intensity",intensity,0,400);load("MaximumBlurLength",limit,25,1200);
 load("ObjectMotionScale",object_gain,0,400);load("MotionEdgeProtection",edge,0,100);
 load("MotionRejection",motion_rejection,0,100);load("ThinGeometryRecovery",thin_recovery,0,100);
 load("FoliageEdgeRefinement",foliage,0,100);load("ZeroVectorFallback",zero_fallback,0,100);
}
void overlay(effect_runtime*){
 std::scoped_lock l(mu);
 if(ImGui::Checkbox("Enabled",&enabled))reshade::set_config_value(nullptr,section,"Enabled",enabled?1:0);
 auto slider=[](const char* label,const char* key,int& value,int hi){if(ImGui::SliderInt(label,&value,0,hi,"%d%%"))reshade::set_config_value(nullptr,section,key,value);};
 slider("Motion blur intensity","Intensity",intensity,400);
 float length=limit*.01f;
 if(ImGui::SliderFloat("Maximum blur length",&length,.25f,12.f,"%.2f%%")){limit=int(length*100+.5f);reshade::set_config_value(nullptr,section,"MaximumBlurLength",limit);}
 if(ImGui::CollapsingHeader("Advanced quality controls")){
  slider("Object motion scale","ObjectMotionScale",object_gain,400);
  slider("Motion edge protection","MotionEdgeProtection",edge,100);
  slider("Motion rejection","MotionRejection",motion_rejection,100);
  slider("Thin geometry recovery","ThinGeometryRecovery",thin_recovery,100);
  slider("Foliage edge refinement","FoliageEdgeRefinement",foliage,100);
  slider("Zero-vector camera fallback","ZeroVectorFallback",zero_fallback,100);
 }
}
void device_destroy(device* d){if(internal)return;std::scoped_lock l(mu);if(owner.Get()==reinterpret_cast<ID3D11Device*>(d->get_native())){internal=true;velocity.Reset();velocity_device.Reset();velocity_copy_srv.Reset();velocity_copy.Reset();copy_device.Reset();reset();internal=false;}}
}
extern "C" __declspec(dllexport) bool AddonInit(HMODULE addon,HMODULE reshade_module){
 wchar_t exe[32768]{};GetModuleFileNameW(nullptr,exe,32768);auto name=wcsrchr(exe,L'\\');if(_wcsicmp(name?name+1:exe,L"GRW.exe"))return false;
 if(!reshade::register_addon(addon,reshade_module))return false;
 g_log=fopen("WildlandsVectorMotionBlur.log","w");if(g_log){fprintf(g_log,"Wildlands Vector Motion Blur v1.0\n");fflush(g_log);}
 load_settings();
 reshade::register_event<E::init_pipeline>(init);reshade::register_event<E::destroy_pipeline>(destroy);reshade::register_event<E::destroy_device>(device_destroy);reshade::register_event<E::draw>(direct);reshade::register_event<E::draw_indexed>(indexed);reshade::register_event<E::reshade_present>(present);reshade::register_overlay("Vector Motion Blur",overlay);return true;
}
extern "C" __declspec(dllexport) void AddonUninit(HMODULE addon,HMODULE reshade_module){
 reshade::unregister_overlay("Vector Motion Blur",overlay);reshade::unregister_event<E::reshade_present>(present);reshade::unregister_event<E::draw>(direct);reshade::unregister_event<E::draw_indexed>(indexed);reshade::unregister_event<E::init_pipeline>(init);reshade::unregister_event<E::destroy_pipeline>(destroy);reshade::unregister_event<E::destroy_device>(device_destroy);
 {std::scoped_lock l(mu);internal=true;velocity.Reset();velocity_device.Reset();velocity_copy_srv.Reset();velocity_copy.Reset();copy_device.Reset();reset();internal=false;if(g_log){fprintf(g_log,"matches=%u replacements=%u skips=%u\n",matches,passes,skips);fclose(g_log);g_log=nullptr;}}
 reshade::unregister_addon(addon,reshade_module);
}
