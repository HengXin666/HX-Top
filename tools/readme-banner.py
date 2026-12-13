#!/usr/bin/env python3
# Writes docs/images/banner.svg from the UI v7 Overview screenshot and the blog mascot, in the banner style of HXLoLi-DeskLyrics
import base64
import io
import pathlib

from PIL import Image

ROOT = pathlib.Path(__file__).resolve().parent.parent
SHOT = ROOT / "docs/screenshots/ui-v7/overview-dark.jpg"
MASCOT = ROOT / "data/resources/mascot/happy.png"
OUT = ROOT / "docs/images/banner.svg"
VERSION = "v0.2.1"

im = Image.open(SHOT).convert("RGB")
w, h = im.size
crop = im.crop((w * 300 // 1440, 0, w, h * 570 // 900)).resize(
    (1200, 600), Image.LANCZOS
)
buf = io.BytesIO()
crop.save(buf, "WEBP", quality=58, method=6)
data = base64.b64encode(buf.getvalue()).decode()
girl = Image.open(MASCOT).convert("RGBA")
buf = io.BytesIO()
girl.save(buf, "WEBP", quality=88, method=6)
girl_data = base64.b64encode(buf.getvalue()).decode()
girl_h = 360
girl_w = round(girl.width * girl_h / girl.height)

title = "HX-Top"
subtitle = "Linux 任务管理器 · 问题清单 · 来源归属 · 存储清理"
tagline = "哪些要处理 · 它是什么 · 谁启动的"
meta = f"{VERSION}  ·  Rust / GTK 4  ·  UI v7  ·  HXLoLi 看板娘"

svg = f"""<svg xmlns="http://www.w3.org/2000/svg" width="1200" height="600" viewBox="0 0 1200 600" role="img" aria-label="{title}">
<style>.sw{{animation:sw 8s ease-in-out 1s infinite}}@keyframes sw{{0%{{transform:translateX(-200px) skewX(-20deg)}}30%,100%{{transform:translateX(1400px) skewX(-20deg)}}}}
.k{{animation:k 4.8s linear infinite}}@keyframes k{{0%{{transform:scaleX(0)}}70%,100%{{transform:scaleX(1)}}}}
@media (prefers-reduced-motion:reduce){{*{{animation:none!important}}}}</style>
<defs>
  <linearGradient id="hg" x1="0" y1="0" x2="1" y2="1"><stop offset="0" stop-color="#ff88ff"/><stop offset="1" stop-color="#bc8cff"/></linearGradient>
  <linearGradient id="shade" x1="0" x2="1"><stop offset="0" stop-color="#0d1117" stop-opacity=".97"/><stop offset=".42" stop-color="#0d1117" stop-opacity=".9"/><stop offset=".5" stop-color="#0d1117" stop-opacity=".86"/><stop offset=".8" stop-color="#0d1117" stop-opacity=".2"/></linearGradient>
  <linearGradient id="swg" x1="0" x2="1"><stop offset="0" stop-color="#fff" stop-opacity="0"/><stop offset=".5" stop-color="#ff88ff" stop-opacity=".18"/><stop offset="1" stop-color="#fff" stop-opacity="0"/></linearGradient>
  <clipPath id="card"><rect width="1200" height="600" rx="40"/></clipPath>
  <clipPath id="kc"><rect class="k" x="72" y="330" width="520" height="50" style="transform-origin:72px 0"/></clipPath>
</defs>
<g clip-path="url(#card)">
  <rect width="1200" height="600" fill="#0d1117"/>
  <image href="data:image/webp;base64,{data}" x="0" y="0" width="1200" height="600" preserveAspectRatio="xMidYMid slice"/>
  <rect width="1200" height="600" fill="url(#shade)"/>
  <image href="data:image/webp;base64,{girl_data}" x="{1150 - girl_w}" y="{600 - girl_h}" width="{girl_w}" height="{girl_h}"/>
  <rect class="sw" x="0" y="0" width="140" height="600" fill="url(#swg)"/>
</g>
<rect x="1.5" y="1.5" width="1197" height="597" rx="38.5" fill="none" stroke="#30363d" stroke-width="3"/>
<g font-family="-apple-system,BlinkMacSystemFont,'Segoe UI','Noto Sans',Helvetica,Arial,'PingFang SC','Hiragino Sans','Microsoft YaHei','Noto Sans CJK SC',sans-serif">
  <text x="72" y="140" font-size="28" fill="#ff88ff" font-weight="600">Heng_Xin / 在做</text>
  <text x="72" y="232" font-size="84" font-weight="800" fill="url(#hg)">{title}</text>
  <text x="72" y="286" font-size="26" fill="#c9d1d9">{subtitle}</text>
  <text x="72" y="364" font-size="30" font-weight="700" fill="#ffffff" fill-opacity=".28">{tagline}</text>
  <text x="72" y="364" font-size="30" font-weight="700" fill="url(#hg)" clip-path="url(#kc)">{tagline}</text>
  <text x="72" y="498" font-size="24" fill="#e6edf3" font-family="ui-monospace,SFMono-Regular,'SF Mono',Menlo,Consolas,'Liberation Mono',monospace">{meta}</text>
</g>
</svg>
"""
OUT.parent.mkdir(parents=True, exist_ok=True)
OUT.write_text(svg)
print(f"{OUT.relative_to(ROOT)}: {len(svg)} bytes")
