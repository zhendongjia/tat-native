#include "stack.h"
#include <cstdio>
#include <future>
#include <deque>
#ifdef Q_OS_WIN
#include <io.h>
#include <fcntl.h>
#endif
using namespace art;
using namespace std;
namespace {
constexpr int W=1920, H=1080, FPS=30;
const QColor navy("#102141"),blue("#185af4"),dark("#091e41"),mint("#4df0d0"),grey("#496180"),ice("#eef5ff"),slate("#acc7ef"),white("#ffffff");
const QString family="Microsoft YaHei UI", code="Consolas", latin="Segoe UI";
QImage all,filtered,compare,edit;
double sat(double x){return clamp(x,0.,1.);}
double ease(double x){ x=sat(x);return x*x*(3-2*x); }
double pop(double x){return 1-pow(1-sat(x),4);}
double in(double t,double offset=0,double span=.62){return pop((t-offset)/span);}
struct Shot {
    QPainter &p;
    double t;
    void block(double x,double y,double w,double h,double r,QColor bg,QColor stroke=Qt::transparent,double sw=1) {
        p.setBrush(bg);
        p.setPen(stroke.alpha()?QPen(stroke,sw):QPen(Qt::NoPen));
        p.drawRoundedRect(QRectF(x,y,w,h),r,r);
    }
    void text(double x,double base,const QString &s,int size,QColor color,int weight=500,
              const QString &font=family,double space=0,int align=0) {
        QFont f(font);if(font==family)f.setFamilies({latin,family});f.setPixelSize(size);f.setWeight(QFont::Weight(weight));
        f.setLetterSpacing(QFont::AbsoluteSpacing,space);
        f.setHintingPreference(QFont::PreferNoHinting);
        p.setPen(color);p.setFont(f);
        double pad=align?QFontMetricsF(f).horizontalAdvance(s)*align*.5:0;
        p.drawText(QPointF(x-pad,base),s);
    }
    template<class F>void rise(double k,F body,double delta=38){
        if(k<=0)return;
        p.save();p.setOpacity(p.opacity()*k);p.translate(0,(1-k)*delta);body();p.restore();
    }
    void mark(double x,double y,double size){
        p.save();p.translate(x,y);p.scale(size/100,size/100);
        block(0,0,100,100,24,blue);
        for(int k=0;k<3;k++) block(22,22+k*22,56-k*12,10,5,k==2?mint:white);
        p.restore();
    }
    void brand(bool night=false){
        mark(108,71,60);text(187,118,"TAT Native",47,night?white:navy,720,latin,-1.8);
    }
    void wires(double tm,double y=640,double amplitude=130,bool night=false){
        p.save();
        for(int i=0;i<25;++i){
            double shift=(i-12)*8.5;
            QPainterPath line;
            line.moveTo(-40,y+shift*1.4+sin(tm*.7)*48);
            line.cubicTo(570,y+amplitude*1.7+shift,554,y-amplitude*1.8-shift+cos(tm)*35,1170,y+shift*.55);
            line.cubicTo(1670,y+amplitude*1.2+shift,1580,y-amplitude*1.3+shift*1.8,1990,y-amplitude*2-shift);
            QLinearGradient g(0,0,1850,0);
            g.setColorAt(0,alpha(blue,.02));g.setColorAt(.25,alpha(blue,.06));g.setColorAt(.58,alpha(night?slate:blue,.22));g.setColorAt(1,alpha(blue,.33));
            p.setBrush(Qt::NoBrush);p.setPen(QPen(g,1.35));p.drawPath(line);
            if (i%5==1) {
                QPointF pos=line.pointAtPercent(fmod(.4+tm*.095+i*.175,1.));
                halo(p,pos.x(),pos.y(),22,22,alpha(blue,.45));
                block(pos.x()-4,pos.y()-4,8,8,4,night?mint:blue);
            }
        }
        p.restore();
    }
    void bg(bool night=false){
        QLinearGradient g(0,0,1600,1080);
        g.setColorAt(0,night?QColor("#091836"):white);
        g.setColorAt(1,night?QColor("#102853"):QColor("#e3eeff"));
        p.fillRect(QRectF(0,0,W,H),g);
        halo(p,1460,392,830,672,night?QColor(24,84,199,80):QColor(117,169,255,54));
        p.setPen(QPen(night?QColor(170,200,255,18):QColor(58,116,243,27),2.5,Qt::SolidLine,Qt::RoundCap));
        for(int x=905;x<W;x+=35) for(int y=10;y<H;y+=35)p.drawPoint(x,y);
    }
    void opening(double u){
        bg();
        wires(t,868,110);
        double enter=in(u,0,.92);
        p.save();
        p.translate(1360,530+(1-enter)*140);p.scale(.88+enter*.32,.88+enter*.32);p.translate(-450,-375);
        stack(p,t,.18+.82*in(u,.12,1),-.14*(1-enter)-.018*sin(t), (u-1)/1.5);
        p.restore();
        rise(in(u,.08),[&]{
            mark(132,197,100);
            text(264,279,"TAT Native",102,navy,750,latin,-4.5);
        });
        rise(in(u,.36),[&]{text(123,486,"从千万行日志中",109,navy,720,family,-3);});
        rise(in(u,.57),[&]{text(123,631,"锁定关键线程",122,blue,720,family,-3);});
        rise(in(u,.86),[&]{text(130,783,"跨平台原生日志分析工具",44,grey,510,family,3);});
    }
    QString time(int i) {
        static const int ms[]{10,12,19,21,28,30,37,43,66};
        return QString("08:12:44.%1").arg(ms[i],3,10,QChar('0'));
    }
    int tid(int i) {
        static const int ids[]{18,18,18,182,18,27,18,27,27};
        return ids[i];
    }
    QString msg(int i){
        static const QStringList msgs={"还未开始","启动扫描","载入索引","其他线程","缓存读取超时","启动重试","旧线程","连接超时","重试结束"};
        return msgs[i];
    }
    QString level(int i){
        return (i==1||i==5)?"START":i==2?"INFO":i==8?"DONE":"ERROR";
    }
    void search(double u){
        bg(true);brand(true);
        rise(in(u),[&]{text(110,290,"搜索 ERROR，找到 5 条报错。",83,white,700,family,-1);});
        double collapse=ease((u-2.6)/.72);
        rise(in(u,.18),[&]{
            block(115,385,525,91,18,alpha(white,.07),QColor("#3b5f96"),2);
            p.setBrush(Qt::NoBrush);p.setPen(QPen(slate,4));p.drawEllipse(QPointF(165,425),16,16);
            p.drawLine(176,437,191,452);
            int chars=clamp(int((u-.5)*6.0),0,5);
            text(222,445,QString("ERROR").left(chars)+(u<1.7?"|":""),48,white,650,code);
        });
        rise(in(u,1.46),[&]{text(104,709,"5",215,mint,700,latin,-8);text(269,694,"/  9 行",61,slate,650);});
        rise(in(u,2.92),[&]{text(114,833,"哪些属于当前任务？",48,white,650);});
        int hit=0;
        for (int i=0;i<9;++i) {
            bool error=level(i)=="ERROR";
            double y=405+i*67 + (459+hit*95-(405+i*67))*collapse;
            double highlight=error ? in(u,1.26+hit*.16,.35):0.;
            double show=in(u,.09+i*.053,.48)*(error?1:1-collapse);
            rise(show,[&]{
                if (highlight>0.)block(735,y-47,1066*highlight,63,9,alpha(QColor("#5897ff"),.16*highlight));
                text(768,y,QString::number(i+1),32,slate,500,code);
                text(846,y,time(i),35,slate,500,code);
                text(1155,y,"tid="+QString::number(tid(i)),37,white,500,code);
                text(1365,y,level(i),37,highlight?QColor("#ffcd7c"):slate,650,code);
                text(1533,y,msg(i),34,highlight?white:slate,510);
            },28);
            hit+=error;
        }
    }
    void capture(double u){
        bg();brand();
        rise(in(u),[&]{text(110,304,"捕获线程号，交给下一条规则。",83,navy,700,family,-1);});
        rise(in(u,.3),[&]{
            block(120,405,1680,240,31,white,QColor("#ccddfc"),2);
            text(169,486,"从 START 行捕获",35,grey,600);
            text(166,594,"START tid=",67,navy,600,code);
            block(535,526,181,88,13,QColor("#e4ebff"));
            text(546,594,"(\\d+)",65,blue,650,code);
            text(909,588,"变量名",39,grey,500);
            block(1068,528,141,77,12,QColor("#e3efff"));text(1099,584,"tid",52,blue,600,code);
            double flip=ease((u-3.45)/.45);
            text(1350,489,"当前线程",32,grey,500);
            p.save();p.setClipRect(1340,505,422,119);
            text(1348,589-flip*120,"tid=18",72,blue,650,code);
            text(1348,709-flip*120,"tid=27",72,blue,650,code);
            p.restore();
        });
        rise(in(u,1.47),[&]{
            block(120,681,1680,235,31,navy);
            text(169,759,"只匹配同一线程的错误",35,slate,550);
            text(166,866,"\\btid=",65,white,600,code);
            text(380,866,"$" "{tid}",65,mint,650,code);
            text(595,866,"\\b.*ERROR",65,white,600,code);
            auto value=u<3.72?QString("18"):QString("27");
            rise(in(u,2.25),[&]{
                block(1114,778,626,118,16,alpha(mint,.10));
                text(1148,853,"tid="+value,45,mint,650,code);
                text(1346,853,"ERROR",44,white,650,code);
                text(1504,853,value=="18"?"缓存读取超时":"连接超时",34,white,500);
            });
        });
        if(u>=.9 && u<2.58) {
            double k=ease((u-.9)/1.63);
            QPointF pt(615-138*k,623+174*k);
            halo(p,pt.x(),pt.y(),66,66,alpha(blue,.26));
            block(pt.x()-10,pt.y()-10,20,20,10,blue,white,2);
        }
    }
    void tracking(double u){
        bg(true);brand(true);
        auto locked=ease((u-3.11)/.4);
        rise(in(u),[&]{text(110,286,"留下 2 条真正相关的报错。",86,white,700,family,-2);});
        rise(in(u,.22),[&]{
            block(118,372,758,93,47,QColor("#1c3661"));
            block(125+377*locked,379,366,79,40,blue);
            text(308,433,"跟随最新线程",36,locked>.5?slate:white,600,family,0,1);
            text(685,433,"锁定首个线程",36,locked>.5?white:slate,600,family,0,1);
        });
        for(int j=0;j<2;j++){
            double y=527+161*j;
            rise(in(u,.5+j*.19),[&]{
                block(118,y,1680,136,24,alpha(white,.065),alpha(slate,.23),2);
                p.save();p.setClipRect(QRectF(119,y,1678,136));
                auto row=[&](int id,double dy){
                    double baseline=y+84+dy;
                    text(179,baseline,"L"+QString::number(id+1),41,slate,500,code);
                    text(360,baseline,time(id),49,white,500,code);
                    text(792,baseline,"tid="+QString::number(tid(id)),53,mint,650,code);
                    text(1091,baseline,"ERROR",50,QColor("#ffcb79"),600,code);
                    text(1375,baseline,msg(id),43,white,600);
                };
                if(j==0) row(4,0);
                else {row(7,-locked*160);row(6,160-locked*160);}
                p.restore();
            });
        }
        rise(in(u,1.12),[&]{text(123,950,locked>.5?"锁定后，只看线程 18 的后续错误。":"线程从 18 切换到 27，规则随之更新。",40,slate,500);});
    }
    void interface(double u){
        bg();brand();
        double first=ease((u-1.2)/.47),second=ease((u-3.31)/.49),third=ease((u-4.46)/.53);
        QString headline=u<1.68 ? "展开规则，查看命中" : u<3.8 ? "只看命中，保留原行号" : "对照原文，读回上下文";
        text(1818,124,headline,55,navy,670,family,-1,2);
        const double zoom=.567 + .042*in(u,.1,1.61)-.037*in(u,4.25,1.2);
        auto w=2400*zoom,h=1440*zoom;
        auto x=960-w/2,y=609-h/2;
        halo(p,960,850,w*.65,261,alpha(blue,.21));
        block(x-1,y-1,w+2,h+2,20,white,QColor("#a1bbf7"),2);
        p.save();p.translate(x,y);p.scale(zoom,zoom);
        QPainterPath clip;clip.addRoundedRect(QRectF(0,0,2400,1440),30,30);p.setClipPath(clip);
        const QImage &image = u<1.68 ? all : u<3.8?filtered:compare;
        p.setRenderHint(QPainter::SmoothPixmapTransform);
        p.drawImage(0,0,image);
        double xx=860+1235*first+204*second-1550*third;
        double yy=516-306*first+131*third;
        for(double cue:{1.66,3.77,4.99}) {
            double s=(u-cue)/.51;
            if(s>0 && s<1){
                p.setPen(QPen(alpha(blue,1-s),7));p.setBrush(alpha(blue,.17*(1-s)));
                p.drawEllipse(QPointF(xx,yy),28+55*s,28+55*s);
            }
        }
        p.translate(xx,yy);
        p.setPen(QPen(white,4));p.setBrush(navy);
        p.drawPolygon(QPolygonF{{0,0},{10,61},{24,45},{37,67},{49,60},{36,38},{59,35}});
        p.restore();
    }
    void benchmark(double u){
        bg();brand();
        rise(in(u),[&]{text(102,315,"4.27 GB 的日志，搜索要多久？",86,navy,710,family,-2);});
        rise(in(u,.19),[&]{
            text(110,485,"45,175,900 行   /   43,811 行命中",44,grey,550);
            text(97,792,QString::number(qRound(201*in(u,.43,1.05))),284,blue,755,latin,-12.);
            text(605,788,"ms",87,blue,600,latin,-3);
            text(121,891,"普通文本搜索",43,navy,600);
        });
        for(int i=0;i<2;i++){
            double y=518+i*194;
            rise(in(u,.68+i*.29),[&]{
                text(947,y,i?"PCRE2 正则":"普通文本",36,navy,590);
                text(1784,y,i?"245 ms":"201 ms",44,navy,650,latin,0,2);
                block(945,y+42,838,48,15,QColor("#d8e6fb"));
                block(945,y+42,838*(i?1.:.82)*in(u,.78+i*.29,.91),48,15,i?QColor("#90affe"):blue);
            });
        }
        rise(in(u,1.49),[&]{text(119,993,"Windows 实测  ·  已加载到内存  ·  同一关键词，5 次搜索耗时中位数  ·  两种方式命中行一致",30,grey,480);});
    }
    void end(double u){
        bg();wires(t,816,73);
        QLinearGradient mask(540,0,1380,0);mask.setColorAt(0,alpha(ice,0));mask.setColorAt(.33,alpha(ice,.89));mask.setColorAt(.76,alpha(ice,.93));mask.setColorAt(1,alpha(ice,0));p.fillRect(0,0,W,H,mask);
        auto k=in(u);
        p.save();p.translate(960,291+55*(1-k));p.scale(.52,.52);p.translate(-450,-390);
        stack(p,t,k,.05*sin(t),u-.66);p.restore();
        rise(in(u,.21),[&]{text(960,643,"TAT Native",153,navy,740,latin,-6,1);});
        rise(in(u,.58),[&]{text(960,755,"Windows     /     macOS     /     Linux",52,blue,600,latin,.4,1);});
        rise(in(u,1.0),[&]{
            block(500,834,920,113,56,navy);
            text(960,906,"打开「帮助」，体验线程追踪示例",42,white,580,family,0,1);
        });
    }
    void frame(){
        auto n=t<4?0:int((t-4)/6)+1;
        double u=n==0?t:t-4-(n-1)*6;
        switch(n){
        case 0: opening(u);break;
        case 1: search(u);break;
        case 2: capture(u);break;
        case 3: tracking(u);break;
        case 4: interface(u);break;
        case 5: benchmark(u);break;
        default:end(u);break;
        }
        double remain=(n==0?4.:6.)-u;
        if(remain<.28 && n<6) {
            double width=ease((.28-remain)/.28)*2110;
            p.fillRect(QRectF(0,0,width,H),blue);
            p.fillRect(QRectF(width-20,0,20,H),mint);
        }
        if(n>0 && u<.26) {
            double start=ease(u/.26)*2030;
            p.fillRect(QRectF(start,0,2030,H),blue);
            p.fillRect(QRectF(start-18,0,18,H),mint);
        }
    }
};
QImage render(int frame){
    QImage img(W,H,QImage::Format_RGB32);
    QPainter painter(&img);
    painter.setRenderHint(QPainter::Antialiasing);
    painter.setRenderHint(QPainter::TextAntialiasing);
    Shot shot{painter,frame/double(FPS)};
    shot.frame();
    painter.end();
    return img;
}
}
int main(int argc,char **argv){
    QGuiApplication app(argc,argv);
    if(app.arguments().contains("--art")){
        for(int n:{1,2}){
            QImage img(n*900,n*800,QImage::Format_ARGB32_Premultiplied);
            img.fill(Qt::transparent);QPainter p(&img);p.scale(n,n);stack(p);p.end();
            if(!img.save(n==2?"stack.png":"preview.png"))return 1;
        }
        return 0;
    }
    for(auto item:QList<QPair<QImage*,QString>>{{&all,"all"},{&filtered,"filtered"},{&compare,"compare"}}){
        if (!item.first->load("shots/"+item.second+".png")||item.first->size()!=QSize(2400,1440))return 2;
    }
    if(app.arguments().contains("--proof")){
        for(int n:{65,259,386,434,550,618,692,736,820,956,1110}){
            auto img=render(n);
            if(n==65)img.save("poster.jpg","jpg",94);
            if(!img.scaledToWidth(960,Qt::SmoothTransformation).save(QString("proof-%1.jpg").arg(n),"jpg",94))return 3;
        }
        return 0;
    }
#ifdef Q_OS_WIN
    _setmode(_fileno(stdout),_O_BINARY);
#endif
    deque<future<QImage>> queue;
    for(int n=0;n<40*FPS+5;++n){
        if(n<40*FPS)queue.emplace_back(async(launch::async,render,n));
        if(n<5)continue;
        auto img=queue.front().get();queue.pop_front();
        if (fwrite(img.constBits(),1,img.sizeInBytes(),stdout)!=size_t(img.sizeInBytes()))return 4;
    }
    return fflush(stdout)!=0;
}
