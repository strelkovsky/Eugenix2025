#version 460
layout(location=0) in vec3 worldPos;
layout(location=1) in vec3 localPos;
layout(location=2) flat in vec3 normal;
layout(location=3) flat in vec4 surface;
layout(location=4) flat in vec4 camera;
layout(location=5) flat in vec4 impact;
layout(location=6) flat in float age;
layout(location=0) out vec4 color;

float band(float x, float halfWidth)
{
    float w = max(fwidth(x)*.55,.0001);
    return 1.-smoothstep(halfWidth-w,halfWidth+w,abs(x));
}

// Stencilled lane numbers on the back wall.
float digit(vec2 q, int number)
{
    const int mask[] = int[](63,6,91,79,102,109);
    const vec2 ends[] = vec2[](vec2(0,1), vec2(.5,.5), vec2(.5,-.5), vec2(0,-1),
                               vec2(-.5,-.5),vec2(-.5,.5),vec2(0,0));
    float d = 10.;
    for(int i=0;i<7;i++)
    {
        if((mask[number] & (1<<i))==0) continue;
        vec2 halfSize = ends[i].x==0. ? vec2(.43,.079) : vec2(.079,.43);
        vec2 edge = abs(q-ends[i])-halfSize;
        d = min(d,max(edge.x,edge.y));
    }
    return 1.-smoothstep(-.012,.012,d);
}

void main()
{
    int kind = int(surface.a);
    vec3 n = normal;
    vec3 p = worldPos;
    vec2 uv = abs(n.z)>.5 ? p.xy : abs(n.x)>.5 ? p.zy : p.xz;
    vec2 face = abs(n.z)>.5 ? localPos.xy : abs(n.x)>.5 ? localPos.zy : localPos.xz;
    vec3 base = surface.rgb;
    vec3 glow = vec3(0);
    vec3 view = normalize(camera.xyz-p);
    float edge = max(abs(face.x),abs(face.y));
    float seam = min(abs(fract(uv.x*.5)-.5),abs(fract(uv.y*.5)-.5));
    float grain = fract(52.982 * fract(dot(gl_FragCoord.xy,vec2(.06711,.005837))))-.5;
    float pool = .5+.5*cos(p.x*2.37);
    if (kind==0 || kind==8)
    {
        base *= .75+.25*smoothstep(0.,.9,p.y);
        base *= 1.-.45*band(seam,.005);
        base += vec3(.08)*band(edge-.987,.009);
        base *= .82+.18*pool;
        if (p.z < -9.98 && n.z>.9 && abs(p.x)<6.6)
        {
            int lane = int(floor(p.x/2.65 + 2.5));
            vec2 q = vec2(p.x-(float(lane)-2.)*2.65,p.y-5.06)*2.25;
            float number = digit(q+vec2(.73,0),0)+digit(q-vec2(.73,0),lane+1);
            base = mix(base,vec3(.69,.81,.82),number);
            glow += vec3(.08,.22,.24)*exp(-abs(p.y-5.88)*3.);
        }
        if (kind==8)
            base += vec3(.09,.15,.18)*band(abs(p.x)-4.9,.85);
    }
    else if (kind==1)
    {
        base *= .65+.13*pool;
        base *= .55+.45*smoothstep(0.,2.,min(7.5-abs(p.x),9.5-abs(p.z)));
        base *= 1.-.53*band(seam,.006);
        float lane = abs(fract(p.x/2.65+.5)-.5)*2.65;
        float line = band(lane-1.08,.018);
        float dash = band(lane,.028)*step(.65,fract(p.z));
        base += vec3(.22,.37,.38)*(line+dash)*step(p.z,1.);
        float tape = band(p.z-1.,.092);
        base = mix(base,mix(vec3(.08),vec3(.95,.50,.1),step(.46,fract((p.x-p.z)*2.))),tape);
        // Faded strip-light reflections and soft contact under the five plinths.
        vec3 h = p + (p-camera.xyz)*(6.5/camera.y);
        glow += vec3(.16,.23,.27)*exp(-abs(abs(h.x)-4.9)*1.8)*(1.-smoothstep(6.,11.,abs(h.z)));
        for(int i=0;i<5;i++)
        {
            float z = -3.-float(i%2)*2.2-(i==2?3.8:0.);
            vec2 q = abs(p.xz-vec2(float(i-2)*2.65,z))-vec2(1.05,.46);
            base *= 1.-.77*exp(-length(max(q,0.))*3.);
            glow += vec3(.32,.08,.012)*exp(-length(q+vec2(1.05,.46))*1.6);
        }
    }
    else if(kind==2 || kind==7)
    {
        glow = base*(kind==7 ? 1.3 : .94);
        base *= .22;
    }
    else if(kind==3)
        base *= mix(.12,1.,step(.5,fract((uv.x-uv.y)*2.)));
    else if (kind==4 || kind==5)
    {
        float r = length(face);
        if(n.z<.99 || r>1.) discard;
        vec3 accent = base;
        base = vec3(.045,.065,.09);
        glow = accent*(band(r-.905,.048)+.55*band(r-.74,.014)+.4*band(r-.47,.012));
        glow += vec3(.95,.98,1)*band(r-.98,.012);
        glow += accent*.55*band(min(abs(face.x),abs(face.y)),.015)*step(.56,r)*step(r,.8);
        if(kind==4)
        {
            glow += accent*(1.-smoothstep(.24,.26,r))*(.92+.08*sin(camera.w*4.));
            glow += vec3(.82,.55,.3)*band(r-.26,.015);
            glow += accent*.14*exp(-abs(r-.9)*11.);
        }
        else
        {
            vec2 a=vec2(-.34,.0), b=vec2(-.09,-.22), c=vec2(.36,.26);
            vec2 ab=b-a, bc=c-b;
            float d=min(length(face-a-ab*clamp(dot(face-a,ab)/dot(ab,ab),0.,1.)),
                        length(face-b-bc*clamp(dot(face-b,bc)/dot(bc,bc),0.,1.)));
            glow += accent*(1.-smoothstep(.045,.068,d));
        }
    }
    else if (kind==6)
    {
        float r = length(face);
        if(r>.96+grain*.08) discard;
        glow = vec3(1,.31,.05)*exp(-age*3.)*band(r-.63,.19);
        base *= .5+band(r-.8,.1);
    }
    vec3 delta = impact.xyz-p;
    float light = .55+.38*max(dot(n,normalize(vec3(.4,.8,.55))),0.)+.1*pool;
    vec3 rgb = base*light + glow;
    rgb += vec3(1,.43,.12)*impact.w*max(dot(n,delta),0.)/(.21+dot(delta,delta));
    rgb += vec3(.025,.12,.15)*exp(-abs(abs(p.x)-7.6)*1.45);
    rgb += vec3(.055,.105,.12)*pow(max(0.,1.-abs(dot(view,n))),4.);
    rgb = mix(rgb, vec3(.24,.35,.42), smoothstep(4.,24.,distance(camera.xyz,p))*.31);
    color = vec4(rgb+grain*.017,1);
}
