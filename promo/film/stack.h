#pragma once
#include <QtGui>
#include <cmath>
#include <algorithm>

namespace art {
constexpr double pi = 3.141592653589793;
inline QColor alpha(QColor c, double a) {
    c.setAlphaF(std::clamp(a,0.,1.));
    return c;
}
inline void halo(QPainter &p, double x, double y, double w, double h, QColor color) {
    p.save();
    p.translate(x,y);
    p.scale(w,h);
    QRadialGradient g(0,0,1);
    g.setColorAt(0,color);
    g.setColorAt(.48,alpha(color,color.alphaF()*.54));
    g.setColorAt(1,alpha(color,0));
    p.setPen(Qt::NoPen);
    p.setBrush(g);
    p.drawEllipse(QPointF(0,0),1,1);
    p.restore();
}
inline QPainterPath tile(double size=390, double r=74) {
    QPainterPath t;
    t.addRoundedRect(QRectF(-size/2,-size/2,size,size),r,r);
    return t;
}
inline void layer(QPainter &p, double y, int z, double spin, double shine) {
    bool top = z==0;
    const double depth = top ? 49 : 21;
    const double a = -.493 + spin;
    auto flat = QTransform(std::cos(a),.99*std::sin(a),-1.73*std::sin(a),.635*std::cos(a),450,y);
    auto original = p.worldTransform();
    const auto slab = flat.map(tile());
    QRectF box=slab.boundingRect();
    p.save();
    p.setPen(Qt::NoPen);
    QLinearGradient bevel(box.left(),0,box.right(),0);
    if (top) {
        bevel.setColorAt(0,"#5586ff"); bevel.setColorAt(.052,"#204ddf");
        bevel.setColorAt(.34,"#1235bd");bevel.setColorAt(.46,"#173bdb");
        bevel.setColorAt(.525,"#4b7aff");bevel.setColorAt(.57,"#1647e9");
        bevel.setColorAt(.74,"#0b3bd9");bevel.setColorAt(.91,"#244eef");
        bevel.setColorAt(1,"#739bff");
    } else {
        bevel.setColorAt(0,QColor(66,122,255,195));
        bevel.setColorAt(.046,QColor(251,255,255,224));
        bevel.setColorAt(.09,QColor(148,185,255,177));
        bevel.setColorAt(.36,QColor(87,133,239,145));
        bevel.setColorAt(.485,QColor(141,179,255,190));
        bevel.setColorAt(.531,QColor(255,255,255,233));
        bevel.setColorAt(.573,QColor(75,130,255,176));
        bevel.setColorAt(.78,QColor(119,166,255,188));
        bevel.setColorAt(.95,QColor(224,250,255,220));
        bevel.setColorAt(1,QColor(91,142,255,204));
    }
    QPainterPath side;
    side.setFillRule(Qt::WindingFill);
    const QPolygonF points = slab.toFillPolygon(QTransform::fromScale(4,4));
    QPolygonF seam;
    for(auto pt:points) seam << pt/4;
    QPolygonF wall;
    auto order=[](QPointF a, QPointF b){return a.x()<b.x();};
    int right=int(std::max_element(seam.cbegin(),seam.cend(),order)-seam.cbegin());
    int left=int(std::min_element(seam.cbegin(),seam.cend(),order)-seam.cbegin());
    for(int i=right;;i=(i+1)%seam.size()) {
        wall << seam[i];
        if(i==left)break;
    }
    for (qsizetype i=wall.size();i>0;--i) wall << wall[i-1]+QPointF(0,depth);
    side.addPolygon(wall);
    p.setPen(QPen(alpha(QColor("#2858ed"),top?.5:.65),1.15));
    p.setBrush(bevel);
    p.drawPath(side);
    p.setPen(QPen(alpha(Qt::white,.66),1.5));
    p.setBrush(Qt::NoBrush);
    p.drawPolyline(wall.constData()+wall.size()/2,wall.size()/2);
    p.setWorldTransform(flat,true);
    QLinearGradient surface(-200,-175,180,220);
    if(top) {
        surface.setColorAt(0,"#87bbff");
        surface.setColorAt(.12,"#5393ff");
        surface.setColorAt(.45,"#2867ff");
        surface.setColorAt(.85,"#1249ee");
        surface.setColorAt(1,"#3271ff");
    } else {
        surface.setColorAt(0,QColor(212,234,255,227));
        surface.setColorAt(.28,QColor(132,170,253,195));
        surface.setColorAt(.61,QColor(91,144,255,162));
        surface.setColorAt(.93,QColor(209,237,255,187));
        surface.setColorAt(1,QColor(246,255,255,223));
    }
    p.setPen(QPen(alpha(Qt::white,.94),3.25));
    p.setBrush(surface);
    p.drawPath(tile());
    p.setClipPath(tile());
    p.setPen(Qt::NoPen);
    if(top) {
        QLinearGradient spec(-214,-185,146,173);
        spec.setColorAt(0,alpha(Qt::white,.53));
        spec.setColorAt(.22,alpha(Qt::white,0));
        spec.setColorAt(.40,alpha(Qt::white,.025));
        spec.setColorAt(.65,alpha(Qt::white,0));
        spec.setColorAt(1,alpha(Qt::white,.11));
        p.fillPath(tile(),spec);
        if (shine>=0 && shine<1) {
            auto cx=-480+960*shine;
            QLinearGradient beam(cx-86,0,cx+85,-65);
            beam.setColorAt(0,alpha(Qt::white,0));beam.setColorAt(.6,alpha(Qt::white,.19));beam.setColorAt(1,alpha(Qt::white,0));
            p.fillPath(tile(),beam);
        }
        p.setPen(QPen(alpha(Qt::white,.28),1.7));
        p.setBrush(Qt::NoBrush);
        p.drawPath(tile(379,70));
        for(int k=0;k<3;k++) {
            const QRectF strip(-110,-103+k*85,223-k*55,34);
            p.setPen(Qt::NoPen);
            for(int j=12;j>=1;--j) {
                p.setBrush(j>6 ? QColor(10,40,170,19): QColor(199,224,255,252));
                p.drawRoundedRect(strip.translated(-j*.36,j*.76),17,17);
            }
            QLinearGradient in(-120,-20,112,40);
            in.setColorAt(0,k==2 ? QColor("#9dfff0"):QColor("#ffffff"));
            in.setColorAt(1,k==2 ? QColor("#34e3d1"):QColor("#f4fbff"));
            p.setBrush(in);p.setPen(QPen(QColor(255,255,255,174),1));
            p.drawRoundedRect(strip,17,17);
        }
    } else {
        p.setBrush(Qt::NoBrush);
        p.setPen(QPen(QColor(230,249,255,201),2.2));
        p.drawPath(tile(374,66));
        p.setPen(QPen(QColor(245,255,255,153),1.25));
        for(int i=-166;i<=166;i+=17) {
            p.drawLine(i,-192,i,192);p.drawLine(-192,i,192,i);
        }
        p.setPen(Qt::NoPen);
        p.setBrush(QColor(241,252,255,137));
        for(int i=0;i<4;i++) p.drawRoundedRect(QRectF(-134,103+16*i,140-17*i,5),2.5,2.5);
        QRadialGradient shadow(45,16,250);
        shadow.setColorAt(0,QColor(4,34,172,211));
        shadow.setColorAt(.52,QColor(16,54,201,166));
        shadow.setColorAt(1,QColor(46,91,235,0));
        p.fillPath(tile(),shadow);
        QLinearGradient glint(-120,130,220,120);
        glint.setColorAt(0,alpha(Qt::white,0));glint.setColorAt(.46,alpha(Qt::white,0));
        glint.setColorAt(.55,alpha(Qt::white,.19));glint.setColorAt(.69,alpha(Qt::white,0));
        glint.setColorAt(1,alpha(Qt::white,.72));
        p.fillPath(tile(),glint);
    }
    p.setWorldTransform(original);
    p.restore();
}
inline void stack(QPainter &p, double t=0, double unfold=1, double spin=0, double shine=-1) {
    p.save();
    p.setRenderHint(QPainter::Antialiasing);
    halo(p,465,612,412,169,QColor(44,99,228,68));
    halo(p,440,646,267,108,QColor(48,89,217,53));
    for(int k=2;k>=0;--k) {
        double cy=378+(k-1)*122*unfold+std::sin(t*2+k*.4)*6;
        layer(p,cy,k,spin*(1-.16*k),shine);
    }
    p.restore();
}
}
