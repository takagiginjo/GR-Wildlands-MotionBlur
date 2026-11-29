#include <windows.h>
#include <d3d11_1.h>
#include <wrl/client.h>
#include <imgui.h>
#include <include/reshade.hpp>
#include <algorithm>
#include <atomic>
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
extern "C" __declspec(dllexport) const char* DESCRIPTION="Experimental native RG16F motion blur on temporal display output";
namespace {
std::mutex mu;
thread_local bool internal=false;
std::unordered_set<uint64_t> targets;
bool enabled=false,debug=false,sky=false;
int diagnostic=0;
int intensity=100,limit=300,rejection=0;
unsigned matches=0,passes=0,skips=0;
FILE* g_log=nullptr;
ComPtr<ID3D11Device> owner;
ComPtr<ID3D11ComputeShader> cs;
ComPtr<ID3D11Buffer> settings,mat;
ComPtr<ID3D11Texture2D> scene,result;
ComPtr<ID3D11ShaderResourceView> scene_srv;
ComPtr<ID3D11UnorderedAccessView> result_uav;
ComPtr<ID3D11SamplerState> sampler;
UINT width=0,height=0;
void reset(){scene_srv.Reset();result_uav.Reset();scene.Reset();result.Reset();cs.Reset();settings.Reset();mat.Reset();sampler.Reset();owner.Reset();width=height=0;}
uint32_t crc(const void* p,size_t n){uint32_t c=~0u;auto b=static_cast<const unsigned char*>(p);for(size_t i=0;i<n;i++){c^=b[i];for(int j=0;j<8;j++)c=(c>>1)^(0xedb88320u&(0u-(c&1)));}return ~c;}
void init(device* d,pipeline_layout,uint32_t n,const pipeline_subobject* objects,pipeline p){
 if(internal||d->get_api()!=device_api::d3d11)return;
 for(uint32_t i=0;i<n;i++)if(objects[i].type==pipeline_subobject_type::pixel_shader&&objects[i].count&&objects[i].data){
 auto s=static_cast<const shader_desc*>(objects[i].data);if(s->code&&s->code_size==4164&&crc(s->code,s->code_size)==0xB7909055){std::scoped_lock l(mu);targets.insert(p.handle);if(g_log){fprintf(g_log,"Temporal shader detected\n");fflush(g_log);}}}
}
void destroy(device*,pipeline p){if(internal)return;std::scoped_lock l(mu);targets.erase(p.handle);}
bool ensure(ID3D11Device* d,UINT w,UINT h){
 if(owner.Get()==d&&width==w&&height==h&&scene&&result&&cs&&settings&&mat&&sampler)return true;
 reset();owner=d;
 D3D11_TEXTURE2D_DESC td{};td.Width=w;td.Height=h;td.MipLevels=td.ArraySize=1;td.Format=DXGI_FORMAT_R10G10B10A2_UNORM;td.SampleDesc.Count=1;td.Usage=D3D11_USAGE_DEFAULT;td.BindFlags=D3D11_BIND_SHADER_RESOURCE;
 D3D11_TEXTURE2D_DESC ud=td;ud.BindFlags=D3D11_BIND_UNORDERED_ACCESS;
 D3D11_FEATURE_DATA_FORMAT_SUPPORT2 support{};support.InFormat=ud.Format;
 if(FAILED(d->CheckFeatureSupport(D3D11_FEATURE_FORMAT_SUPPORT2,&support,sizeof(support)))||!(support.OutFormatSupport2&D3D11_FORMAT_SUPPORT2_UAV_TYPED_STORE)){reset();return false;}
 D3D11_BUFFER_DESC bd{};bd.ByteWidth=32;bd.Usage=D3D11_USAGE_DYNAMIC;bd.BindFlags=D3D11_BIND_CONSTANT_BUFFER;bd.CPUAccessFlags=D3D11_CPU_ACCESS_WRITE;
 D3D11_BUFFER_DESC md{};md.ByteWidth=304;md.Usage=D3D11_USAGE_DEFAULT;md.BindFlags=D3D11_BIND_CONSTANT_BUFFER;
 D3D11_SAMPLER_DESC sd{};sd.Filter=D3D11_FILTER_MIN_MAG_MIP_LINEAR;sd.AddressU=sd.AddressV=sd.AddressW=D3D11_TEXTURE_ADDRESS_CLAMP;sd.MaxLOD=D3D11_FLOAT32_MAX;
 if(FAILED(d->CreateComputeShader(blur_cs,sizeof(blur_cs),nullptr,cs.GetAddressOf()))||FAILED(d->CreateTexture2D(&td,nullptr,scene.GetAddressOf()))||FAILED(d->CreateTexture2D(&ud,nullptr,result.GetAddressOf()))||FAILED(d->CreateShaderResourceView(scene.Get(),nullptr,scene_srv.GetAddressOf()))||FAILED(d->CreateUnorderedAccessView(result.Get(),nullptr,result_uav.GetAddressOf()))||FAILED(d->CreateBuffer(&bd,nullptr,settings.GetAddressOf()))||FAILED(d->CreateBuffer(&md,nullptr,mat.GetAddressOf()))||FAILED(d->CreateSamplerState(&sd,sampler.GetAddressOf()))){reset();return false;}
 width=w;height=h;return true;
}
template<class T> bool draw(command_list* cmd,T issue){
 if(internal||cmd->get_device()->get_api()!=device_api::d3d11)return false;
 auto ctx=reinterpret_cast<ID3D11DeviceContext*>(cmd->get_native());if(!ctx||ctx->GetType()!=D3D11_DEVICE_CONTEXT_IMMEDIATE)return false;
 ComPtr<ID3D11PixelShader> ps;ctx->PSGetShader(ps.GetAddressOf(),nullptr,nullptr);
 std::scoped_lock l(mu);if(!ps||!targets.count(reinterpret_cast<uintptr_t>(ps.Get())))return false;
 ++matches;if(!enabled)return false;
 auto skip=[&](const char* why){if(++skips<=8&&g_log){fprintf(g_log,"skip: %s\n",why);fflush(g_log);}return false;};
 ComPtr<ID3D11RenderTargetView> rt[8];ComPtr<ID3D11DepthStencilView> ds;
 ID3D11RenderTargetView* views[8]{};ctx->OMGetRenderTargets(8,views,ds.GetAddressOf());for(int i=0;i<8;i++)rt[i].Attach(views[i]);
 if(!rt[0]||!rt[1])return skip("missing MRT");
 ComPtr<ID3D11Resource> r0,r1;rt[0]->GetResource(r0.GetAddressOf());rt[1]->GetResource(r1.GetAddressOf());
 ComPtr<ID3D11Texture2D> tex;if(!r0||!r1||r0.Get()==r1.Get()||FAILED(r0.As(&tex)))return skip("MRT identity");
 D3D11_TEXTURE2D_DESC td{};tex->GetDesc(&td);
 if(td.Format!=DXGI_FORMAT_R10G10B10A2_UNORM||td.MipLevels!=1||td.ArraySize!=1||td.SampleDesc.Count!=1)return skip("RT0 format");
 ComPtr<ID3D11ShaderResourceView> v,depth;ctx->PSGetShaderResources(5,1,v.GetAddressOf());ctx->PSGetShaderResources(2,1,depth.GetAddressOf());
 if(!v||!depth)return skip("missing velocity/depth");
 auto valid=[&](ID3D11ShaderResourceView* s,bool velocity){D3D11_SHADER_RESOURCE_VIEW_DESC vd{};s->GetDesc(&vd);ComPtr<ID3D11Resource> r;s->GetResource(r.GetAddressOf());ComPtr<ID3D11Texture2D> t;if(!r||FAILED(r.As(&t)))return false;D3D11_TEXTURE2D_DESC x{};t->GetDesc(&x);return vd.ViewDimension==D3D11_SRV_DIMENSION_TEXTURE2D&&vd.Texture2D.MostDetailedMip==0&&x.Width==td.Width&&x.Height==td.Height&&x.SampleDesc.Count==1&&(!velocity||vd.Format==DXGI_FORMAT_R16G16_FLOAT);};
 if(!valid(v.Get(),true)||!valid(depth.Get(),false))return skip("velocity/depth dimensions");
 ComPtr<ID3D11ComputeShader> busy;ctx->CSGetShader(busy.GetAddressOf(),nullptr,nullptr);if(busy)return skip("CS busy");
 ID3D11UnorderedAccessView* check[8]{};ctx->CSGetUnorderedAccessViews(0,8,check);bool occupied=false;for(auto u:check)if(u){occupied=true;u->Release();}if(occupied)return skip("UAV busy");
 ComPtr<ID3D11Device> dev;ctx->GetDevice(dev.GetAddressOf());
 internal=true;
 if(!ensure(dev.Get(),td.Width,td.Height)){internal=false;return skip("allocation or RGB10 UAV store unsupported");}
 // Copy the exact native CB5 slice, including D3D11.1 range binding.
 ComPtr<ID3D11Buffer> cb;ComPtr<ID3D11DeviceContext1> c1;UINT first=0,count=0;ctx->QueryInterface(IID_PPV_ARGS(c1.GetAddressOf()));
 if(c1)c1->PSGetConstantBuffers1(5,1,cb.GetAddressOf(),&first,&count);else ctx->PSGetConstantBuffers(5,1,cb.GetAddressOf());
 bool matrix=false;
 if(cb){D3D11_BUFFER_DESC b{};cb->GetDesc(&b);if(first*16u+304u<=b.ByteWidth&&(!count||count>=19)){
 D3D11_BOX box{first*16u,0,0,first*16u+304u,1,1};
 if(c1){c1->CopySubresourceRegion1(mat.Get(),0,0,0,0,cb.Get(),0,&box,0);matrix=true;}else if(first==0&&b.ByteWidth==304){ctx->CopyResource(mat.Get(),cb.Get());matrix=true;}}}
 float params[8]={intensity*.01f,limit*.0001f,rejection*.01f,debug?1.f:0.f,matrix&&sky?1.f:0.f,matrix?1.f:0.f,float(diagnostic),0};
 D3D11_MAPPED_SUBRESOURCE m{};if(FAILED(ctx->Map(settings.Get(),0,D3D11_MAP_WRITE_DISCARD,0,&m))){internal=false;return skip("map");}memcpy(m.pData,params,sizeof(params));ctx->Unmap(settings.Get(),0);
 ID3D11ShaderResourceView* old_srv[3]{};ID3D11Buffer* old_cb[2]{};ID3D11SamplerState* old_sampler=nullptr;
 ctx->CSGetShaderResources(0,3,old_srv);ctx->CSGetConstantBuffers(0,2,old_cb);ctx->CSGetSamplers(0,1,&old_sampler);
 // Execute the original resolve, preserving the second output (native history).
 issue(ctx);
 ctx->OMSetRenderTargets(0,nullptr,nullptr);
 ctx->CopyResource(scene.Get(),tex.Get());
 ID3D11ShaderResourceView* srvs[3]={scene_srv.Get(),v.Get(),depth.Get()};
 ID3D11Buffer* buffers[2]={settings.Get(),matrix?mat.Get():nullptr};ID3D11SamplerState* smp=sampler.Get();ID3D11UnorderedAccessView* u=result_uav.Get();UINT keep=~0u;
 ctx->CSSetShader(cs.Get(),nullptr,0);ctx->CSSetShaderResources(0,3,srvs);ctx->CSSetConstantBuffers(0,2,buffers);ctx->CSSetSamplers(0,1,&smp);ctx->CSSetUnorderedAccessViews(0,1,&u,&keep);
 ctx->Dispatch((td.Width+7)/8,(td.Height+7)/8,1);
 ID3D11UnorderedAccessView* nil=nullptr;ctx->CSSetUnorderedAccessViews(0,1,&nil,&keep);
 ctx->CSSetShader(nullptr,nullptr,0);ctx->CSSetShaderResources(0,3,old_srv);ctx->CSSetConstantBuffers(0,2,old_cb);ctx->CSSetSamplers(0,1,&old_sampler);
 for(auto s:old_srv)if(s)s->Release();for(auto b:old_cb)if(b)b->Release();if(old_sampler)old_sampler->Release();
 ctx->CopyResource(tex.Get(),result.Get());
 UINT n=8;while(n&&!views[n-1])--n;ctx->OMSetRenderTargets(n,views,ds.Get());
 internal=false;
 if(++passes==1||passes%300==0){if(g_log){fprintf(g_log,"passes=%u matches=%u skips=%u size=%ux%u matrix=%d intensity=%d limit=%d diagnostic=%d RT0 only\n",passes,matches,skips,td.Width,td.Height,matrix,intensity,limit,diagnostic);fflush(g_log);}}
 return true;
}
bool direct(command_list* c,uint32_t v,uint32_t n,uint32_t f,uint32_t i){if(v==~0u)return false;return draw(c,[&](ID3D11DeviceContext* x){x->DrawInstanced(v,n,f,i);});}
bool indexed(command_list* c,uint32_t v,uint32_t n,uint32_t f,int32_t b,uint32_t i){return draw(c,[&](ID3D11DeviceContext* x){x->DrawIndexedInstanced(v,n,f,b,i);});}
void overlay(effect_runtime*){std::scoped_lock l(mu);ImGui::Checkbox("Enabled",&enabled);ImGui::SliderInt("Motion blur intensity",&intensity,0,400,"%d%%");float length=limit*.01f;if(ImGui::SliderFloat("Maximum blur length",&length,.25f,12.f,"%.2f%%"))limit=int(length*100+.5f);ImGui::SliderInt("Motion rejection",&rejection,0,100,"%d%%");ImGui::Checkbox("Sky camera reprojection",&sky);ImGui::Checkbox("Show motion (debug)",&debug);ImGui::Combo("Output diagnostic",&diagnostic,"Normal\0Magenta RT0 proof\0Raw velocity\0Fixed horizontal blur\0");ImGui::Text("Temporal matches: %u | blur passes: %u | skips: %u",matches,passes,skips);}
void device_destroy(device* d){if(internal)return;std::scoped_lock l(mu);if(owner.Get()==reinterpret_cast<ID3D11Device*>(d->get_native())){internal=true;reset();internal=false;}}
}
extern "C" __declspec(dllexport) bool AddonInit(HMODULE addon,HMODULE reshade_module){
 wchar_t exe[32768]{};GetModuleFileNameW(nullptr,exe,32768);auto name=wcsrchr(exe,L'\\');if(_wcsicmp(name?name+1:exe,L"GRW.exe"))return false;
 if(!reshade::register_addon(addon,reshade_module))return false;
 g_log=fopen("WildlandsVectorMotionBlur.log","w");if(g_log){fprintf(g_log,"Wildlands v0.1a loaded\n");fflush(g_log);}
 reshade::register_event<E::init_pipeline>(init);reshade::register_event<E::destroy_pipeline>(destroy);reshade::register_event<E::destroy_device>(device_destroy);reshade::register_event<E::draw>(direct);reshade::register_event<E::draw_indexed>(indexed);reshade::register_overlay("Vector Motion Blur",overlay);return true;
}
extern "C" __declspec(dllexport) void AddonUninit(HMODULE addon,HMODULE reshade_module){
 reshade::unregister_overlay("Vector Motion Blur",overlay);reshade::unregister_event<E::draw>(direct);reshade::unregister_event<E::draw_indexed>(indexed);reshade::unregister_event<E::init_pipeline>(init);reshade::unregister_event<E::destroy_pipeline>(destroy);reshade::unregister_event<E::destroy_device>(device_destroy);
 {std::scoped_lock l(mu);internal=true;reset();internal=false;if(g_log){fprintf(g_log,"matches=%u passes=%u skips=%u\n",matches,passes,skips);fclose(g_log);g_log=nullptr;}}
 reshade::unregister_addon(addon,reshade_module);
}
