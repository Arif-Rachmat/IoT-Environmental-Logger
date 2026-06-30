import os
import gzip
import re

Import("env")

def clean_javascript(js_code):
    # Protect strings while matching single-line and multi-line comments
    pattern = re.compile(
        r'(?P<string>"[^"\\]*(?:\\.[^"\\]*)*"|\'[^\'\\]*(?:\\.[^\'\\]*)*\'|`[^`\\]*(?:\\.[^`\\]*)*`)'
        r'|(?P<block_comment>/\*.*?\*/)'
        r'|(?P<line_comment>//.*?$)',
        re.DOTALL | re.MULTILINE
    )
    def replace(match):
        if match.group('string'):
            return match.group('string')  # Leave strings untouched (protects https:// urls)
        return ''  # Delete the comments
    return pattern.sub(replace, js_code)

def build_web_assets(*args, **kwargs):
    print("-------------------------------------------------------")
    print("Executing Production Web Asset Compilation Pipeline...")
    
    html_dir = os.path.join("src", "web")
    html_path = os.path.join(html_dir, "index.html")
    css_path = os.path.join(html_dir, "style.css")
    js_path = os.path.join(html_dir, "script.js")
    output_h_path = os.path.join("src", "web_assets.h")

    if not os.path.exists(html_path):
        print(f"Skipping asset compilation: {html_path} not found.")
        return

    with open(html_path, "r", encoding="utf-8") as f:
        html = f.read()
    with open(css_path, "r", encoding="utf-8") as f:
        css = f.read()
    with open(js_path, "r", encoding="utf-8") as f:
        js = f.read()

    # Clean and minify HTML, CSS, and JS
    html = re.sub(r'', '', html, flags=re.DOTALL)
    css = re.sub(r'/\*.*?\*/', '', css, flags=re.DOTALL) 
    css = re.sub(r'\s+', ' ', css).strip()               
    js = clean_javascript(js)
    js = re.sub(r'\s+', ' ', js).strip()                 

    # Merge CSS and JS into HTML by replacing the <link> and <script> tags with inline content
    html = html.replace('<link rel="stylesheet" href="style.css">', f'<style>{css}</style>')
    html = html.replace('<script src="script.js"></script>', f'<script>{js}</script>')
    
    html = re.sub(r'\s+', ' ', html)
    html = re.sub(r'> <', '><', html).strip()
    
    # Compress using GZIP maximum level (9)
    compressed = gzip.compress(html.encode("utf-8"), compresslevel=9)
    
    # Generate PROGMEM Hex Array
    hex_bytes = [f"0x{b:02x}" for b in compressed]
    lines = [", ".join(hex_bytes[i : i + 12]) for i in range(0, len(hex_bytes), 12)]
    array_content = ",\n  ".join(lines)

    header_template = f"""#ifndef WEB_ASSETS_H
#define WEB_ASSETS_H

#include <Arduino.h>

// warning: Automatically generated file. DO NOT MANUALLY EDIT!.
const uint8_t dashboard_html_gz[] PROGMEM = {{
  {array_content}
}};
const size_t dashboard_html_gz_len = {len(compressed)};

#endif
"""
    with open(output_h_path, "w", encoding="utf-8") as f:
        f.write(header_template)
        
    print(f"Successfully compiled frontend assets! Original size: {len(html)} bytes -> GZipped: {len(compressed)} bytes.")
    print("-------------------------------------------------------")

env.AddPreAction("$BUILD_DIR/src/main.cpp.o", build_web_assets)