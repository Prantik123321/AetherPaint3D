#include "viewport.h"

#include <QKeyEvent>
#include <QMouseEvent>
#include <QOpenGLContext>
#include <QPainter>
#include <QTabletEvent>
#include <cmath>
#include <glm/gtc/type_ptr.hpp>
#include <glm/gtc/matrix_transform.hpp>

namespace ap {

static const char* kMeshVs = R"(#version 330 core
layout(location=0) in vec3 aPos; layout(location=1) in vec3 aN;
layout(location=2) in vec2 aUv; layout(location=3) in vec4 aT;
uniform mat4 mvp;
out vec3 P; out vec3 N; out vec2 UV; out vec4 T;
void main(){ P=aPos; N=aN; UV=vec2(aUv.x, 1.0-aUv.y); T=aT; gl_Position=mvp*vec4(aPos,1.0); })";

static const char* kMeshFs = R"(#version 330 core
in vec3 P; in vec3 N; in vec2 UV; in vec4 T;
out vec4 frag;
uniform sampler2D tex[8];   // base rough metal normal height ao opacity emissive
uniform sampler2D envMap; uniform sampler2D shadowMap; uniform mat4 lightVP; uniform int hasShadow, shadowLightIndex;
uniform vec3 eye; uniform int view; uniform float exposure, envRot, envIntensity, envLods;
uniform int lightCount; uniform int lightType[8]; uniform vec3 lightPos[8]; uniform vec3 lightColor[8];
uniform float lightAngle[8];
uniform vec3 brushPos; uniform float brushRadius, pixelSize; uniform int flatColor;
const float PI=3.14159265;
vec3 lin(vec3 c){ return pow(c, vec3(2.2)); }
vec3 env(vec3 d, float lod){
  float u = atan(d.x,-d.z)/(2.0*PI)+0.5+envRot;
  float v = acos(clamp(d.y,-1.0,1.0))/PI;
  return textureLod(envMap, vec2(u,v), lod).rgb*envIntensity;
}
float shadowVisibility(vec3 worldPos, vec3 normal, vec3 lightDir){
  vec4 clip=lightVP*vec4(worldPos,1.0);
  vec3 q=clip.xyz/clip.w*0.5+0.5;
  if(q.z>1.0 || q.z<0.0 || any(lessThan(q.xy,vec2(0.0))) || any(greaterThan(q.xy,vec2(1.0)))) return 1.0;
  float bias=max(0.0007*(1.0-dot(normal,lightDir)),0.00012);
  vec2 texel=1.0/vec2(textureSize(shadowMap,0));
  float visible=0.0;
  for(int y=-1;y<=1;y++) for(int x=-1;x<=1;x++){
    float depth=texture(shadowMap,q.xy+vec2(x,y)*texel).r;
    visible += q.z-bias <= depth ? 1.0 : 0.0;
  }
  return visible/9.0;
}
void main(){
  if(flatColor==1){ frag=vec4(1.0,0.62,0.15,1.0); return; }
  vec3 n = normalize(N);
  vec3 V = normalize(eye-P);
  vec3 color;
  if(view==1){
    float d = max(dot(n,V),0.0);
    color = vec3(0.12+0.55*d);
  } else if(view>=2){
    int c = view-2; // sampler arrays need constant indices in GLSL 3.30
    color = c==0 ? texture(tex[0],UV).rgb : c==1 ? texture(tex[1],UV).rgb : c==2 ? texture(tex[2],UV).rgb :
            c==3 ? texture(tex[3],UV).rgb : c==4 ? texture(tex[4],UV).rgb : c==5 ? texture(tex[5],UV).rgb :
            c==6 ? texture(tex[6],UV).rgb : texture(tex[7],UV).rgb;
  } else {
    if(texture(tex[6],UV).r < 0.5) discard;
    vec3 t = normalize(T.xyz - n*dot(n,T.xyz));
    vec3 b = cross(n,t)*T.w;
    vec3 ts = texture(tex[3],UV).xyz*2.0-1.0;
    vec2 step = 1.0/vec2(textureSize(tex[4],0));
    float k = 4.0*float(textureSize(tex[4],0).x)/1024.0;
    float dx = texture(tex[4],UV+vec2(step.x,0)).r - texture(tex[4],UV-vec2(step.x,0)).r;
    float dy = texture(tex[4],UV-vec2(0,step.y)).r - texture(tex[4],UV+vec2(0,step.y)).r;
    ts = normalize(vec3(ts.x-dx*k, ts.y-dy*k, max(ts.z,0.05)));
    n = normalize(t*ts.x + b*ts.y + n*ts.z);
    vec3 base = lin(texture(tex[0],UV).rgb);
    float rough = max(texture(tex[1],UV).r, 0.045);
    float metal = texture(tex[2],UV).r;
    float ao = texture(tex[5],UV).r;
    vec3 f0 = mix(vec3(0.04), base, metal);
    float nv = max(dot(n,V),1e-4);
    vec3 diffuse = env(n, envLods-2.0)*base*(1.0-metal);
    vec3 F = f0 + (max(vec3(1.0-rough),f0)-f0)*pow(1.0-nv,5.0);
    vec3 spec = env(reflect(-V,n), sqrt(rough)*(envLods-2.0)) * F * (1.0-0.5*rough);
    color = (diffuse+spec)*ao + lin(texture(tex[7],UV).rgb)*3.0;
    for(int i=0;i<lightCount;i++){
      vec3 L; float fall=1.0;
      if(lightType[i]==0) L=normalize(lightPos[i]);
      else {
        vec3 d=lightPos[i]-P; float dist=length(d); L=d/dist; fall=10.0/(dist*dist+0.01);
        if(lightType[i]==2) fall*=smoothstep(cos(radians(lightAngle[i])), cos(radians(lightAngle[i]*0.75)), dot(-L,normalize(-lightPos[i])));
      }
      float nl=max(dot(n,L),0.0); if(nl<=0.0) continue;
      vec3 H=normalize(L+V); float nh=max(dot(n,H),0.0), vh=max(dot(V,H),1e-4);
      float a=rough*rough, a2=a*a, dd=nh*nh*(a2-1.0)+1.0;
      float D=a2/(PI*dd*dd);
      float g1=2.0*nv/(nv+sqrt(a2+(1.0-a2)*nv*nv)), g2=2.0*nl/(nl+sqrt(a2+(1.0-a2)*nl*nl));
      vec3 Fr=f0+(1.0-f0)*pow(1.0-vh,5.0);
      float visibility=(hasShadow==1 && i==shadowLightIndex && lightType[i]==0) ? shadowVisibility(P,n,L) : 1.0;
      color += (Fr*(D*g1*g2/(4.0*nv*nl)) + (1.0-Fr)*(1.0-metal)*base/PI)*nl*lightColor[i]*fall*visibility;
    }
    color *= exp2(exposure);
    color = (color*(2.51*color+0.03))/(color*(2.43*color+0.59)+0.14);
    color = pow(clamp(color,0.0,1.0), vec3(1.0/2.2));
  }
  if(brushRadius>0.0){
    float d = length(P-brushPos);
    float ring = 1.0-smoothstep(pixelSize, pixelSize*2.0, abs(d-brushRadius));
    color = mix(color, vec3(dot(color,vec3(0.3,0.6,0.1))>0.55 ? 0.05 : 0.95), ring);
  }
  frag = vec4(color,1.0);
})";

static const char* kSkyVs = R"(#version 330 core
out vec2 p;
void main(){ p=vec2((gl_VertexID<<1)&2, gl_VertexID&2)*2.0-1.0; gl_Position=vec4(p,0.999999,1.0); })";

static const char* kSkyFs = R"(#version 330 core
in vec2 p; out vec4 frag;
uniform sampler2D envMap; uniform mat4 invViewProj; uniform float envRot, envIntensity, exposure;
void main(){
  vec4 a=invViewProj*vec4(p,-1.0,1.0), b=invViewProj*vec4(p,1.0,1.0);
  vec3 d=normalize(b.xyz/b.w-a.xyz/a.w);
  vec2 uv=vec2(atan(d.x,-d.z)/6.2831853+0.5+envRot, acos(clamp(d.y,-1.0,1.0))/3.14159265);
  vec3 c=textureLod(envMap,uv,0.0).rgb*envIntensity*exp2(exposure);
  c=(c*(2.51*c+0.03))/(c*(2.43*c+0.59)+0.14);
  frag=vec4(pow(clamp(c,0.0,1.0),vec3(1.0/2.2)),1.0);
})";

static const char* kLineVs = R"(#version 330 core
layout(location=0) in vec3 aPos; layout(location=1) in vec3 aColor;
uniform mat4 mvp; out vec3 c; void main(){ c=aColor; gl_Position=mvp*vec4(aPos,1.0); })";
static const char* kLineFs = R"(#version 330 core
in vec3 c; out vec4 frag; void main(){ frag=vec4(c,1.0); })";

static const char* kDepthVs = R"(#version 330 core
layout(location=0) in vec3 aPos;
uniform mat4 lightVP;
void main(){ gl_Position=lightVP*vec4(aPos,1.0); })";
static const char* kDepthFs = R"(#version 330 core
void main(){ })";

static const char* kGroundVs = R"(#version 330 core
layout(location=0) in vec3 aPos;
uniform mat4 mvp;
out vec3 P;
void main(){ P=aPos; gl_Position=mvp*vec4(aPos,1.0); })";

static const char* kGroundFs = R"(#version 330 core
in vec3 P; out vec4 frag;
uniform sampler2D envMap, shadowMap;
uniform mat4 lightVP;
uniform int hasShadow;
uniform vec3 eye, shadowCenter, shadowLightDir;
uniform vec2 shadowRadius;
uniform float envRot, envIntensity, exposure;
const float PI=3.14159265;
vec3 env(vec3 d, float lod){
  float u=atan(d.x,-d.z)/(2.0*PI)+0.5+envRot;
  float v=acos(clamp(d.y,-1.0,1.0))/PI;
  return textureLod(envMap,vec2(u,v),lod).rgb*envIntensity;
}
float shadowVisibility(vec3 worldPos, vec3 normal, vec3 lightDir){
  vec4 clip=lightVP*vec4(worldPos,1.0);
  vec3 q=clip.xyz/clip.w*0.5+0.5;
  if(q.z>1.0 || q.z<0.0 || any(lessThan(q.xy,vec2(0.0))) || any(greaterThan(q.xy,vec2(1.0)))) return 1.0;
  float bias=max(0.0007*(1.0-dot(normal,lightDir)),0.00012);
  vec2 texel=1.0/vec2(textureSize(shadowMap,0));
  float visible=0.0;
  for(int y=-1;y<=1;y++) for(int x=-1;x<=1;x++){
    float depth=texture(shadowMap,q.xy+vec2(x,y)*texel).r;
    visible += q.z-bias <= depth ? 1.0 : 0.0;
  }
  return visible/9.0;
}
void main(){
  vec3 N=vec3(0.0,1.0,0.0), V=normalize(eye-P);
  vec3 R=reflect(-V,N);
  vec3 diffuse=env(N,4.0)*vec3(0.20,0.21,0.23);
  vec3 spec=env(R,4.0)*0.16;
  vec2 q=(P.xz-shadowCenter.xz)/max(shadowRadius,vec2(0.001));
  float contact=exp(-dot(q,q)*3.2);
  float nearContact=exp(-dot(q,q)*18.0);
  float mapped=hasShadow==1 ? shadowVisibility(P,N,normalize(shadowLightDir)) : 1.0;
  vec3 color=(diffuse+spec)*(1.0-0.38*contact-0.22*nearContact)*mix(0.24,1.0,mapped);
  vec2 cell=abs(fract(P.xz*0.5)-0.5);
  vec2 fw=fwidth(P.xz*0.5);
  float line=1.0-min(min(cell.x/max(fw.x,1e-5),cell.y/max(fw.y,1e-5)),1.0);
  color=mix(color,vec3(0.28,0.31,0.35)*exp2(exposure),line*0.10);
  color*=exp2(exposure);
  color=(color*(2.51*color+0.03))/(color*(2.43*color+0.59)+0.14);
  frag=vec4(pow(clamp(color,0.0,1.0),vec3(1.0/2.2)),1.0);
})";

Viewport::Viewport(Document& doc, QWidget* parent) : QOpenGLWidget(parent), doc_(doc) {
    setMouseTracking(true);
    setFocusPolicy(Qt::StrongFocus);
    setMinimumSize(240, 200);
    airTimer_.setInterval(33);
    QObject::connect(&airTimer_, &QTimer::timeout, this, [this] {
        Hit h;
        if (drag_ == Drag::Paint && pick(last_, h)) {
            const Rect r = doc_.painter.dwell(h, pressure_);
            if (!r.empty()) doc_.pixelsChanged(r, touchedChannels());
        }
    });
}

Viewport::~Viewport() { cleanup(); }

void Viewport::cleanup() {
    if (!ok_ || !context()) return;
    makeCurrent();
    for (auto& set : textures_) glDeleteTextures(ChannelCount, set.data());
    glDeleteTextures(1, &envTex_);
    glDeleteTextures(1, &shadowTex_);
    glDeleteFramebuffers(1, &shadowFbo_);
    const GLuint buffers[] = {vbo_, ebo_, lineVbo_, groundVbo_};
    glDeleteBuffers(4, buffers);
    const GLuint arrays[] = {vao_, lineVao_, emptyVao_, groundVao_};
    glDeleteVertexArrays(4, arrays);
    textures_.clear();
    mesh_.reset();
    sky_.reset();
    line_.reset();
    ground_.reset();
    depth_.reset();
    doneCurrent();
    ok_ = false;
}

void Viewport::initializeGL() {
    if (!initializeOpenGLFunctions()) {
        error_ = "OpenGL 3.3 Core is not available. Update the graphics driver. The 3D view is disabled.";
        if (onReady) onReady();
        return;
    }
    renderer_ = QString::fromLatin1(reinterpret_cast<const char*>(glGetString(GL_RENDERER)));
    auto build = [this](const char* vs, const char* fs) -> std::unique_ptr<QOpenGLShaderProgram> {
        auto p = std::make_unique<QOpenGLShaderProgram>();
        if (!p->addShaderFromSourceCode(QOpenGLShader::Vertex, vs) || !p->addShaderFromSourceCode(QOpenGLShader::Fragment, fs) || !p->link()) {
            error_ = "Shader error: " + p->log();
            qWarning("%s", qPrintable(error_));
            return nullptr;
        }
        return p;
    };
    mesh_ = build(kMeshVs, kMeshFs);
    sky_ = build(kSkyVs, kSkyFs);
    line_ = build(kLineVs, kLineFs);
    ground_ = build(kGroundVs, kGroundFs);
    depth_ = build(kDepthVs, kDepthFs);
    ok_ = mesh_ && sky_ && line_ && ground_ && depth_;
    if (ok_) {
        glGenVertexArrays(1, &vao_);
        glGenVertexArrays(1, &lineVao_);
        glGenVertexArrays(1, &emptyVao_);
        glGenVertexArrays(1, &groundVao_);
        glGenBuffers(1, &groundVbo_);
        glGenBuffers(1, &vbo_);
        glGenBuffers(1, &ebo_);
        glGenBuffers(1, &lineVbo_);
        glGenTextures(1, &envTex_);
        glGenTextures(1, &shadowTex_);
        glGenFramebuffers(1, &shadowFbo_);
        glBindTexture(GL_TEXTURE_2D, shadowTex_);
        glTexImage2D(GL_TEXTURE_2D, 0, GL_DEPTH_COMPONENT24, 512, 512, 0, GL_DEPTH_COMPONENT, GL_FLOAT, nullptr);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_NEAREST);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_NEAREST);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_BORDER);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_BORDER);
        const float border[] = {1,1,1,1};
        glTexParameterfv(GL_TEXTURE_2D, GL_TEXTURE_BORDER_COLOR, border);
        glBindFramebuffer(GL_FRAMEBUFFER, shadowFbo_);
        glFramebufferTexture2D(GL_FRAMEBUFFER, GL_DEPTH_ATTACHMENT, GL_TEXTURE_2D, shadowTex_, 0);
        glDrawBuffer(GL_NONE);
        glReadBuffer(GL_NONE);
        shadowReady_ = glCheckFramebufferStatus(GL_FRAMEBUFFER) == GL_FRAMEBUFFER_COMPLETE;
        glBindFramebuffer(GL_FRAMEBUFFER, defaultFramebufferObject());
        meshDirty_ = texturesDirty_ = envDirty_ = true;
    }
    if (onReady) onReady();
}

void Viewport::uploadMesh() {
    const Mesh& m = doc_.project.mesh;
    // Indices grouped by material for drawing, then by part for highlighting.
    std::vector<uint32_t> idx;
    idx.reserve(m.idx.size() * 2);
    matRanges_.assign(m.materials.size(), {});
    for (uint32_t mat = 0; mat < m.materials.size(); ++mat) {
        matRanges_[mat].first = uint32_t(idx.size());
        for (size_t t = 0; t < m.triCount(); ++t)
            if (m.triMat[t] == mat) idx.insert(idx.end(), m.idx.begin() + long(t * 3), m.idx.begin() + long(t * 3 + 3));
        matRanges_[mat].second = uint32_t(idx.size()) - matRanges_[mat].first;
    }
    partRanges_.clear();
    for (const auto& p : m.parts) {
        const size_t first = std::min<size_t>(p.firstTri, m.triCount()), count = std::min<size_t>(p.triCount, m.triCount() - first);
        partRanges_.push_back({uint32_t(idx.size()), uint32_t(count * 3)});
        idx.insert(idx.end(), m.idx.begin() + long(first * 3), m.idx.begin() + long((first + count) * 3));
    }
    glBindVertexArray(vao_);
    glBindBuffer(GL_ARRAY_BUFFER, vbo_);
    glBufferData(GL_ARRAY_BUFFER, GLsizeiptr(m.v.size() * sizeof(Vertex)), m.v.data(), GL_STATIC_DRAW);
    glBindBuffer(GL_ELEMENT_ARRAY_BUFFER, ebo_);
    glBufferData(GL_ELEMENT_ARRAY_BUFFER, GLsizeiptr(idx.size() * 4), idx.data(), GL_STATIC_DRAW);
    const int sizes[] = {3, 3, 2, 4};
    const size_t offsets[] = {offsetof(Vertex, p), offsetof(Vertex, n), offsetof(Vertex, uv), offsetof(Vertex, t)};
    for (GLuint i = 0; i < 4; ++i) {
        glEnableVertexAttribArray(i);
        glVertexAttribPointer(i, sizes[i], GL_FLOAT, GL_FALSE, sizeof(Vertex), reinterpret_cast<void*>(offsets[i]));
    }
    glBindVertexArray(0);
    meshDirty_ = false;
}

void Viewport::uploadTextures() {
    for (auto& set : textures_) glDeleteTextures(ChannelCount, set.data());
    textures_.assign(doc_.project.sets.size(), {});
    std::vector<Rgba> pixels;
    for (size_t s = 0; s < textures_.size(); ++s) {
        const TextureSet& ts = doc_.project.sets[s];
        glGenTextures(ChannelCount, textures_[s].data());
        pixels.resize(size_t(ts.size) * ts.size);
        for (int c = 0; c < ChannelCount; ++c) {
            ts.composite(c, {0, 0, ts.size, ts.size}, pixels.data());
            glBindTexture(GL_TEXTURE_2D, textures_[s][size_t(c)]);
            glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA8, ts.size, ts.size, 0, GL_RGBA, GL_UNSIGNED_BYTE, pixels.data());
            glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR);
            glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
        }
    }
    if (const GLenum e = glGetError(); e != GL_NO_ERROR)
        doc_.say(QString("OpenGL error 0x%1 while allocating textures. Try a smaller texture size.").arg(e, 0, 16));
    texturesDirty_ = false;
    dirty_.assign(textures_.size(), {});
}

void Viewport::uploadEnvironment() {
    const auto& img = doc_.project.env.image;
    if (!img) return;
    glBindTexture(GL_TEXTURE_2D, envTex_);
    glPixelStorei(GL_UNPACK_ALIGNMENT, 4);
    glTexImage2D(GL_TEXTURE_2D, 0, GL_RGB16F, img->w, img->h, 0, GL_RGB, GL_FLOAT, img->px.data());
    glGenerateMipmap(GL_TEXTURE_2D);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR_MIPMAP_LINEAR);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
    envDirty_ = false;
}

void Viewport::pixelsChanged(int set, Rect r, uint32_t channels) {
    if (set < 0 || size_t(set) >= dirty_.size()) texturesDirty_ = true;
    else {
        dirty_[size_t(set)].first.add(r);
        dirty_[size_t(set)].second |= channels;
    }
    update();
}

void Viewport::flushDirty() {
    std::vector<Rgba> pixels;
    for (size_t s = 0; s < dirty_.size(); ++s) {
        auto& [r, channels] = dirty_[s];
        if (r.empty()) continue;
        const TextureSet& ts = doc_.project.sets[s];
        pixels.resize(size_t(r.w()) * r.h());
        for (int c = 0; c < ChannelCount; ++c) {
            if (!(channels & (1u << c))) continue;
            ts.composite(c, r, pixels.data());
            glBindTexture(GL_TEXTURE_2D, textures_[s][size_t(c)]);
            glTexSubImage2D(GL_TEXTURE_2D, 0, r.x0, r.y0, r.w(), r.h(), GL_RGBA, GL_UNSIGNED_BYTE, pixels.data());
        }
        r = {};
        channels = 0;
    }
}

void Viewport::drawLines(const std::vector<float>& data, const glm::mat4& mvp) {
    line_->bind();
    glUniformMatrix4fv(line_->uniformLocation("mvp"), 1, GL_FALSE, glm::value_ptr(mvp));
    glBindVertexArray(lineVao_);
    glBindBuffer(GL_ARRAY_BUFFER, lineVbo_);
    glBufferData(GL_ARRAY_BUFFER, GLsizeiptr(data.size() * 4), data.data(), GL_STREAM_DRAW);
    for (GLuint i = 0; i < 2; ++i) {
        glEnableVertexAttribArray(i);
        glVertexAttribPointer(i, 3, GL_FLOAT, GL_FALSE, 24, reinterpret_cast<void*>(size_t(i) * 12));
    }
    glDrawArrays(GL_LINES, 0, GLsizei(data.size() / 6));
}

void Viewport::paintGL() {
    if (!ok_) {
        QPainter p(this);
        p.fillRect(rect(), background);
        p.setPen(Qt::white);
        p.drawText(rect().adjusted(20, 20, -20, -20), Qt::AlignCenter | Qt::TextWordWrap, error_);
        return;
    }
    if (doc_.project.sets.empty()) return;
    if (meshDirty_) uploadMesh();
    if (texturesDirty_) uploadTextures();
    if (envDirty_) uploadEnvironment();
    flushDirty();

    const Camera& cam = doc_.project.camera;
    const Environment& env = doc_.project.env;
    const float aspect = float(width()) / std::max(height(), 1);
    const glm::mat4 vp = cam.projection(aspect) * cam.view();
    glm::vec3 eye = cam.position();
    if (cam.ortho) eye = cam.target + glm::normalize(eye - cam.target) * cam.distance * 100.f;

    glClearColor(float(background.redF()), float(background.greenF()), float(background.blueF()), 1);
    glClear(GL_COLOR_BUFFER_BIT | GL_DEPTH_BUFFER_BIT);
    glEnable(GL_DEPTH_TEST);
    glDepthFunc(GL_LEQUAL);
    glDisable(GL_CULL_FACE);
    glActiveTexture(GL_TEXTURE8);
    glBindTexture(GL_TEXTURE_2D, envTex_);

    if (env.visible) {
        sky_->bind();
        glUniformMatrix4fv(sky_->uniformLocation("invViewProj"), 1, GL_FALSE, glm::value_ptr(glm::inverse(vp)));
        sky_->setUniformValue("envMap", 8);
        sky_->setUniformValue("envRot", env.rotation / 360.f);
        sky_->setUniformValue("envIntensity", env.intensity);
        sky_->setUniformValue("exposure", exposure);
        glDepthMask(GL_FALSE);
        glBindVertexArray(emptyVao_);
        glDrawArrays(GL_TRIANGLES, 0, 3);
        glDepthMask(GL_TRUE);
    }


    // Render a 512px directional shadow map once per viewport frame.
    int shadowLight = -1;
    for (int i=0;i<int(doc_.project.lights.size());++i)
        if (doc_.project.lights[size_t(i)].type==LightType::Directional) { shadowLight=i; break; }
    glm::mat4 lightVP(1.0f);
    glm::vec3 shadowDir(0,1,0);
    if (shadowReady_ && shadowLight>=0) {
        glm::vec3 lo,hi; doc_.project.mesh.bounds(lo,hi);
        const glm::vec3 center=(lo+hi)*0.5f;
        const float radius=std::max(glm::length(hi-lo)*1.35f,1.0f);
        shadowDir=glm::normalize(doc_.project.lights[size_t(shadowLight)].pos);
        const glm::vec3 up=std::abs(glm::dot(shadowDir,glm::vec3(0,1,0)))>0.96f ? glm::vec3(0,0,1) : glm::vec3(0,1,0);
        const glm::mat4 lightView=glm::lookAt(center+shadowDir*radius*2.5f,center,up);
        const glm::mat4 lightProj=glm::ortho(-radius,radius,-radius,radius,0.1f,radius*5.0f);
        lightVP=lightProj*lightView;
        glBindFramebuffer(GL_FRAMEBUFFER,shadowFbo_);
        glViewport(0,0,512,512);
        glClear(GL_DEPTH_BUFFER_BIT);
        glEnable(GL_DEPTH_TEST);
        depth_->bind();
        glUniformMatrix4fv(depth_->uniformLocation("lightVP"),1,GL_FALSE,glm::value_ptr(lightVP));
        glBindVertexArray(vao_);
        glDrawElements(GL_TRIANGLES,GLsizei(doc_.project.mesh.idx.size()),GL_UNSIGNED_INT,nullptr);
        glBindVertexArray(0);
        glBindFramebuffer(GL_FRAMEBUFFER,defaultFramebufferObject());
        glViewport(0,0,int(width()*devicePixelRatioF()),int(height()*devicePixelRatioF()));
    }
    glActiveTexture(GL_TEXTURE9);
    glBindTexture(GL_TEXTURE_2D,shadowTex_);

    // A persistent PBR floor is drawn in every workspace and viewport channel.
    // Its soft contact occlusion keeps the model visually grounded on low-end GPUs.
    glm::vec3 floorLo, floorHi;
    doc_.project.mesh.bounds(floorLo, floorHi);
    const glm::vec3 floorCenter = (floorLo + floorHi) * 0.5f;
    const float modelSpan = std::max({floorHi.x-floorLo.x, floorHi.y-floorLo.y, floorHi.z-floorLo.z, 0.5f});
    const float floorY = floorLo.y - modelSpan * 0.012f;
    const float floorSize = std::clamp(modelSpan * 5.0f, 8.0f, 250.0f);
    const float x0=floorCenter.x-floorSize, x1=floorCenter.x+floorSize;
    const float z0=floorCenter.z-floorSize, z1=floorCenter.z+floorSize;
    const float floorVertices[] = {
        x0,floorY,z0, x1,floorY,z0, x1,floorY,z1,
        x0,floorY,z0, x1,floorY,z1, x0,floorY,z1
    };
    ground_->bind();
    glUniformMatrix4fv(ground_->uniformLocation("mvp"),1,GL_FALSE,glm::value_ptr(vp));
    glUniform3fv(ground_->uniformLocation("eye"),1,&eye.x);
    glUniform3fv(ground_->uniformLocation("shadowCenter"),1,&floorCenter.x);
    glUniform2f(ground_->uniformLocation("shadowRadius"),
                std::max((floorHi.x-floorLo.x)*0.72f,0.18f),
                std::max((floorHi.z-floorLo.z)*0.72f,0.18f));
    ground_->setUniformValue("envMap",8);
    ground_->setUniformValue("shadowMap",9);
    ground_->setUniformValue("hasShadow",shadowReady_ && shadowLight>=0 ? 1 : 0);
    glUniformMatrix4fv(ground_->uniformLocation("lightVP"),1,GL_FALSE,glm::value_ptr(lightVP));
    glUniform3fv(ground_->uniformLocation("shadowLightDir"),1,&shadowDir.x);
    ground_->setUniformValue("envRot",env.rotation/360.f);
    ground_->setUniformValue("envIntensity",env.intensity);
    ground_->setUniformValue("exposure",exposure);
    glBindVertexArray(groundVao_);
    glBindBuffer(GL_ARRAY_BUFFER,groundVbo_);
    glBufferData(GL_ARRAY_BUFFER,sizeof(floorVertices),floorVertices,GL_STREAM_DRAW);
    glEnableVertexAttribArray(0);
    glVertexAttribPointer(0,3,GL_FLOAT,GL_FALSE,3*sizeof(float),nullptr);
    glDrawArrays(GL_TRIANGLES,0,6);
    glBindVertexArray(0);

    mesh_->bind();
    glUniformMatrix4fv(mesh_->uniformLocation("mvp"), 1, GL_FALSE, glm::value_ptr(vp));
    for (int c = 0; c < ChannelCount; ++c) mesh_->setUniformValue(qPrintable(QString("tex[%1]").arg(c)), c);
    mesh_->setUniformValue("envMap", 8);
    mesh_->setUniformValue("shadowMap",9);
    mesh_->setUniformValue("hasShadow",shadowReady_ && shadowLight>=0 ? 1 : 0);
    mesh_->setUniformValue("shadowLightIndex",shadowLight);
    glUniformMatrix4fv(mesh_->uniformLocation("lightVP"),1,GL_FALSE,glm::value_ptr(lightVP));
    glUniform3fv(mesh_->uniformLocation("eye"), 1, &eye.x);
    mesh_->setUniformValue("view", view);
    mesh_->setUniformValue("exposure", exposure);
    mesh_->setUniformValue("envRot", env.rotation / 360.f);
    mesh_->setUniformValue("envIntensity", env.intensity);
    mesh_->setUniformValue("envLods", env.image ? float(std::floor(std::log2(float(env.image->w)))) : 8.f);
    const int lights = int(std::min<size_t>(doc_.project.lights.size(), 8));
    mesh_->setUniformValue("lightCount", lights);
    for (int i = 0; i < lights; ++i) {
        const Light& l = doc_.project.lights[size_t(i)];
        const glm::vec3 col = l.color * l.intensity;
        auto loc = [&](const char* n) { return mesh_->uniformLocation(qPrintable(QString("%1[%2]").arg(n).arg(i))); };
        glUniform1i(loc("lightType"), int(l.type));
        glUniform3fv(loc("lightPos"), 1, &l.pos.x);
        glUniform3fv(loc("lightColor"), 1, &col.x);
        glUniform1f(loc("lightAngle"), l.angle);
    }
    const bool cursor = hover_ && (drag_ == Drag::None || drag_ == Drag::Paint);
    glUniform3fv(mesh_->uniformLocation("brushPos"), 1, &hoverHit_.pos.x);
    mesh_->setUniformValue("brushRadius", cursor ? doc_.brush.radius : 0.f);
    mesh_->setUniformValue("pixelSize", cam.distance * std::tan(glm::radians(cam.fov) * 0.5f) * 2 / std::max(height(), 1));
    mesh_->setUniformValue("flatColor", 0);

    glBindVertexArray(vao_);
    auto drawMaterials = [&] {
        for (size_t m = 0; m < matRanges_.size() && m < textures_.size(); ++m) {
            for (int c = 0; c < ChannelCount; ++c) {
                glActiveTexture(GLenum(GL_TEXTURE0 + c));
                glBindTexture(GL_TEXTURE_2D, textures_[m][size_t(c)]);
            }
            glDrawElements(GL_TRIANGLES, GLsizei(matRanges_[m].second), GL_UNSIGNED_INT,
                           reinterpret_cast<void*>(size_t(matRanges_[m].first) * 4));
        }
    };
    glEnable(GL_POLYGON_OFFSET_FILL);
    glPolygonOffset(1, 1);
    drawMaterials();
    glDisable(GL_POLYGON_OFFSET_FILL);
    mesh_->setUniformValue("flatColor", 1);
    glPolygonMode(GL_FRONT_AND_BACK, GL_LINE);
    if (wireframe) drawMaterials();
    if (highlightPart >= 0 && size_t(highlightPart) < partRanges_.size() && partRanges_.size() > 1)
        glDrawElements(GL_TRIANGLES, GLsizei(partRanges_[size_t(highlightPart)].second), GL_UNSIGNED_INT,
                       reinterpret_cast<void*>(size_t(partRanges_[size_t(highlightPart)].first) * 4));
    glPolygonMode(GL_FRONT_AND_BACK, GL_FILL);

    if (grid) {
        glm::vec3 lo, hi;
        doc_.project.mesh.bounds(lo, hi);
        const float s = std::max({hi.x - lo.x, hi.z - lo.z, 0.001f}) / 4;
        std::vector<float> g;
        auto line = [&](glm::vec3 a, glm::vec3 b, glm::vec3 c) {
            for (auto p : {a, b}) g.insert(g.end(), {p.x, p.y, p.z, c.x, c.y, c.z});
        };
        for (int i = -8; i <= 8; ++i) {
            const glm::vec3 c(0.27f);
            line({i * s, lo.y, -8 * s}, {i * s, lo.y, 8 * s}, c);
            line({-8 * s, lo.y, i * s}, {8 * s, lo.y, i * s}, c);
        }
        line({0, lo.y, 0}, {4 * s, lo.y, 0}, {0.9f, 0.25f, 0.25f});
        line({0, lo.y, 0}, {0, lo.y + 4 * s, 0}, {0.3f, 0.85f, 0.3f});
        line({0, lo.y, 0}, {0, lo.y, 4 * s}, {0.3f, 0.5f, 0.95f});
        drawLines(g, vp);
    }
    glBindVertexArray(0);
    glActiveTexture(GL_TEXTURE9);
    glBindTexture(GL_TEXTURE_2D,0);
    glActiveTexture(GL_TEXTURE0);

    // Blender-style orientation gizmo: screen-space X/Y/Z axes stay visible
    // in every workspace and follow the current orbit camera.
    {
        QPainter overlay(this);
        overlay.setRenderHint(QPainter::Antialiasing, true);
        const QPointF origin(width() - 58.0, 58.0);
        const glm::mat4 viewRotation = cam.view();
        const glm::vec3 axes[3] = {{1,0,0},{0,1,0},{0,0,1}};
        const QColor colours[3] = {QColor(235,75,75), QColor(90,210,115), QColor(80,145,245)};
        const char* labels[3] = {"X","Y","Z"};
        overlay.setPen(QPen(QColor(20,22,28,190), 7, Qt::SolidLine, Qt::RoundCap));
        overlay.setBrush(QColor(32,35,42,185));
        overlay.drawEllipse(origin, 34, 34);
        for (int i=0;i<3;++i) {
            glm::vec3 d = glm::vec3(viewRotation * glm::vec4(axes[i],0.0f));
            QPointF end = origin + QPointF(d.x * 27.0, -d.y * 27.0);
            overlay.setPen(QPen(colours[i], 3.0, Qt::SolidLine, Qt::RoundCap));
            overlay.drawLine(origin, end);
            overlay.setBrush(colours[i]);
            overlay.setPen(QPen(QColor(12,14,18), 1));
            overlay.drawEllipse(end, 8, 8);
            overlay.setPen(Qt::white);
            overlay.drawText(QRectF(end.x()-7,end.y()-8,14,16),Qt::AlignCenter,labels[i]);
        }
    }
}

bool Viewport::pick(QPointF p, Hit& h) const {
    if (doc_.project.sets.empty()) return false;
    const glm::vec2 ndc(float(p.x()) / width() * 2 - 1, 1 - float(p.y()) / height() * 2);
    glm::vec3 o, d;
    doc_.project.camera.ray(ndc, float(width()) / std::max(height(), 1), o, d);
    return doc_.bvh.raycast(o, d, h);
}

void Viewport::focusPart(int part) {
    const Mesh& m = doc_.project.mesh;
    if (part >= 0 && size_t(part) < m.parts.size() && m.parts[size_t(part)].triCount) {
        glm::vec3 lo(1e30f), hi(-1e30f);
        const auto& p = m.parts[size_t(part)];
        for (size_t t = p.firstTri; t < size_t(p.firstTri) + p.triCount && t < m.triCount(); ++t)
            for (int k = 0; k < 3; ++k) { lo = glm::min(lo, m.vert(t, k).p); hi = glm::max(hi, m.vert(t, k).p); }
        Camera& c = doc_.project.camera;
        c.target = (lo + hi) * 0.5f;
        c.distance = std::max(glm::length(hi - lo) * 1.6f, 0.01f);
    } else {
        doc_.project.camera.frame(m);
    }
    update();
}

void Viewport::resetCamera() {
    const float fov = doc_.project.camera.fov;
    doc_.project.camera = Camera{};
    doc_.project.camera.fov = fov;
    doc_.project.camera.frame(doc_.project.mesh);
    update();
}

void Viewport::press(QPointF p, Qt::MouseButton button, Qt::KeyboardModifiers mods, float pressure) {
    setFocus();
    last_ = p;
    pressure_ = pressure;
    if (button == Qt::MiddleButton || (button == Qt::RightButton && (mods & Qt::ShiftModifier))) drag_ = Drag::Pan;
    else if (button == Qt::RightButton || (mods & Qt::AltModifier) || spaceDown_) drag_ = Drag::Orbit;
    else if (button == Qt::LeftButton && moveArmed_) {
        doc_.checkpointMesh();
        drag_ = Drag::Move;
        doc_.say(moveAxis_ < 0 ? "Move: free axis. Press X, Y or Z before dragging to constrain." :
                 QString("Move constrained to %1 axis.").arg(QChar('X' + moveAxis_)));
    }
    else if (button == Qt::LeftButton && ok_) {
        Hit h;
        if ((mods & Qt::ControlModifier) && doc_.brush.kind == BrushKind::Clone) {
            if (pick(p, h)) { doc_.painter.setCloneSource(h); doc_.say("Clone source set."); }
            return;
        }
        if (doc_.brush.kind == BrushKind::Clone && !doc_.painter.hasCloneSource()) {
            doc_.say("Ctrl+click the model to choose a clone source first.");
            return;
        }
        if (!doc_.project.mesh.hasUV) { doc_.say("This model has no UVs and cannot be painted."); return; }
        Layer* l = doc_.textures().find(doc_.layer);
        if (!l) { doc_.say("Select a layer to paint on."); return; }
        const bool needsMask = doc_.paintMask || l->type == LayerType::Fill || l->type == LayerType::Group;
        if (doc_.textures().isLocked(doc_.layer)) { doc_.say("The layer is locked."); return; }
        if (needsMask && !l->hasMask) { doc_.say("Fill and group layers are painted through a mask. Add a mask first."); return; }
        Hit first;
        if (!pick(p, first)) return;
        if (doc_.project.mesh.triMat[first.tri] != uint32_t(doc_.set)) {
            doc_.say("That surface belongs to another texture set: " + qs(doc_.project.mesh.materials[doc_.project.mesh.triMat[first.tri]]));
            return;
        }
        doc_.checkpoint();
        doc_.painter.begin(doc_.textures(), uint32_t(doc_.set), doc_.layer, doc_.brush, doc_.paintMask);
        drag_ = Drag::Paint;
        paintSegment(p, p, pressure);
        if (doc_.brush.kind == BrushKind::Airbrush) airTimer_.start();
    }
}

void Viewport::paintSegment(QPointF from, QPointF to, float pressure) {
    const QPointF d = to - from;
    const int steps = std::max(1, int(std::ceil(std::hypot(d.x(), d.y()) / 3.0)));
    Rect dirty;
    for (int i = 1; i <= steps; ++i) {
        Hit h;
        if (!pick(from + d * (double(i) / steps), h) || doc_.project.mesh.triMat[h.tri] != uint32_t(doc_.set)) continue;
        hoverHit_ = h;
        hover_ = true;
        dirty.add(doc_.painter.stroke(h, pressure));
    }
    if (!dirty.empty()) doc_.pixelsChanged(dirty, touchedChannels());
}

uint32_t Viewport::touchedChannels() {
    uint32_t channels = doc_.brush.channels;
    if (const Layer* l = doc_.textures().find(doc_.layer))
        for (int c = 0; c < ChannelCount; ++c)
            if (!l->px[c].empty() || l->type == LayerType::Fill || l->type == LayerType::Group) channels |= 1u << c;
    return channels;
}

void Viewport::drag(QPointF p, float pressure) {
    const QPointF d = p - last_;
    Camera& c = doc_.project.camera;
    pressure_ = pressure;
    if (drag_ == Drag::Orbit) {
        c.yaw -= float(d.x()) * 0.4f;
        c.pitch = glm::clamp(c.pitch + float(d.y()) * 0.4f, -89.f, 89.f);
    } else if (drag_ == Drag::Pan) {
        const glm::mat4 v = c.view();
        const glm::vec3 right(v[0][0], v[1][0], v[2][0]), up(v[0][1], v[1][1], v[2][1]);
        const float k = c.distance * std::tan(glm::radians(c.fov) * 0.5f) * 2 / std::max(height(), 1);
        c.target += (-right * float(d.x()) + up * float(d.y())) * k;
    } else if (drag_ == Drag::Paint) {
        paintSegment(last_, p, pressure);
    } else if (drag_ == Drag::Move) {
        const glm::mat4 v = c.view();
        const glm::vec3 right(v[0][0], v[1][0], v[2][0]), up(v[0][1], v[1][1], v[2][1]);
        const float k = c.distance * std::tan(glm::radians(c.fov) * 0.5f) * 2 / std::max(height(), 1);
        glm::vec3 delta = (-right * float(d.x()) + up * float(d.y())) * k;
        if (moveAxis_ >= 0) {
            const glm::vec3 axis = moveAxis_ == 0 ? glm::vec3(1,0,0) : moveAxis_ == 1 ? glm::vec3(0,1,0) : glm::vec3(0,0,1);
            delta = axis * glm::dot(delta, axis);
        }
        for (auto& vertex : doc_.project.mesh.v) vertex.p += delta;
        doc_.bvh.build(doc_.project.mesh);
        doc_.modified = true;
        meshDirty_ = true;
    }
    last_ = p;
    Hit h;
    hover_ = pick(p, h);
    if (hover_) hoverHit_ = h;
    update();
}

void Viewport::release() {
    if (drag_ == Drag::Paint) {
        doc_.painter.end();
        if (doc_.onLayers) doc_.onLayers();
    }
    airTimer_.stop();
    if (drag_ == Drag::Move) {
        meshDirty_ = true;
        doc_.bvh.build(doc_.project.mesh);
        doc_.say("Object moved.");
    }
    drag_ = Drag::None;
    moveArmed_ = false;
    moveAxis_ = -1;
    update();
}

void Viewport::mousePressEvent(QMouseEvent* e) { if (!tablet_ && drag_ == Drag::None) press(e->position(), e->button(), e->modifiers(), 1); }
void Viewport::mouseMoveEvent(QMouseEvent* e) { if (!tablet_) drag(e->position(), 1); }
void Viewport::mouseReleaseEvent(QMouseEvent*) { if (!tablet_) release(); }

void Viewport::tabletEvent(QTabletEvent* e) {
    const float pr = float(e->pressure() > 0 ? e->pressure() : 1.0);
    if (e->type() == QEvent::TabletPress) { tablet_ = true; press(e->position(), e->button(), e->modifiers(), pr); }
    else if (e->type() == QEvent::TabletMove) drag(e->position(), pr);
    else if (e->type() == QEvent::TabletRelease) { release(); tablet_ = false; }
    e->accept();
}

void Viewport::wheelEvent(QWheelEvent* e) {
    Camera& c = doc_.project.camera;
    const double d = !e->angleDelta().isNull() ? e->angleDelta().y() : e->pixelDelta().y();
    c.distance = glm::clamp(c.distance * float(std::pow(0.999, d)), 0.001f, 1e6f);
    update();
}

void Viewport::keyPressEvent(QKeyEvent* e) {
    if (e->key() == Qt::Key_Space) spaceDown_ = true;
    else if (e->key() == Qt::Key_G && drag_ == Drag::None) {
        moveArmed_ = true; moveAxis_ = -1;
        doc_.say("Move mode: drag with left mouse; press X, Y or Z to constrain.");
    } else if (moveArmed_ && e->key() == Qt::Key_X) moveAxis_ = 0;
    else if (moveArmed_ && e->key() == Qt::Key_Y) moveAxis_ = 1;
    else if (moveArmed_ && e->key() == Qt::Key_Z) moveAxis_ = 2;
    else if (e->key() == Qt::Key_Escape) { moveArmed_ = false; moveAxis_ = -1; doc_.say("Move cancelled."); update(); }
    else QOpenGLWidget::keyPressEvent(e);
}
void Viewport::keyReleaseEvent(QKeyEvent* e) {
    if (e->key() == Qt::Key_Space) spaceDown_ = false;
    else QOpenGLWidget::keyReleaseEvent(e);
}
void Viewport::leaveEvent(QEvent*) { hover_ = false; update(); }

} // namespace ap
