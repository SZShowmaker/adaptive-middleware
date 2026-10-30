"""Run in a disposable copy: binary defaults, configuration and actual generation."""
import json
from pathlib import Path
import subprocess
import sys
import time
import urllib.request
from playwright.sync_api import sync_playwright
ROOT=Path(__file__).resolve().parents[1]
server=subprocess.Popen([sys.executable,str(ROOT/'amw'),'gui','--project','examples/binary/project.cm.json','--port','18779'],cwd=ROOT,stdout=subprocess.PIPE,stderr=subprocess.STDOUT,text=True)
try:
    for _ in range(100):
        try:urllib.request.urlopen('http://127.0.0.1:18779',timeout=1);break
        except Exception:
            if server.poll() is not None:raise RuntimeError(server.stdout.read())
            time.sleep(.1)
    with sync_playwright() as p:
        browser=p.chromium.launch(headless=True,args=['--no-sandbox'])
        page=browser.new_page();errors=[]
        page.on('pageerror',lambda e:errors.append(str(e)))
        page.goto('http://127.0.0.1:18779');page.wait_for_function("document.getElementById('status').textContent.includes('就绪')")
        original=page.evaluate('JSON.stringify(model)')
        def global_settings():
            page.locator('#deployment').click();page.locator('#qosView').select_option('global')
        def apply():
            page.locator('#apply').click();page.locator('#dialog').wait_for(state='hidden')
        global_settings()
        assert page.get_by_label('fastdds.payload_mode',exact=True).input_value()=='binary'
        assert page.get_by_label('fastdds.max_payload_bytes',exact=True).input_value()=='1048576'
        apply();assert page.evaluate('JSON.stringify(model)')==original
        global_settings();page.get_by_label('fastdds.max_payload_bytes',exact=True).fill('65556');apply()
        assert page.evaluate('model.deployment.fastdds.max_payload_bytes')==65556
        page.locator('#undo').click();assert page.evaluate('JSON.stringify(model)')==original
        page.locator('#redo').click()
        global_settings();page.get_by_label('fastdds.payload_mode',exact=True).select_option('typed');apply()
        assert page.evaluate('model.deployment.fastdds.payload_mode')=='typed'
        page.locator('#undo').click()
        global_settings();page.get_by_label('fastdds.max_payload_bytes',exact=True).fill('0')
        page.once('dialog',lambda d:d.accept());page.locator('#apply').click()
        page.wait_for_function("document.getElementById('qosError').textContent.length>0")
        page.get_by_label('fastdds.max_payload_bytes',exact=True).fill('65556');apply()
        page.locator('#validate').click();page.wait_for_function("document.getElementById('status').textContent==='校验通过'")
        page.locator('#generate').click();page.wait_for_function("document.getElementById('status').textContent.startsWith('生成完成')",timeout=180000)
        kit=ROOT/'out/delivery/binary_demo/AmwKit'
        assert not (kit/'generated/wire').exists()
        assert not (kit/'runtime/src/log.cpp').exists()
        contract=json.loads((kit/'metadata/binary-contract.json').read_text())
        assert contract['max_payload_bytes']==65556
        effective=json.loads((kit/'metadata/qos.effective.json').read_text())
        assert effective['instances']['worker_instance']['endpoints']['output.result']['effective']['endpoint.history_memory_policy']=='dynamic_reusable'
        assert not errors,errors
        browser.close();print('PASS: binary defaults, no-op, limit validation, typed switching, undo/redo and generation')
finally:
    server.terminate()
    try:server.wait(timeout=5)
    except subprocess.TimeoutExpired:server.kill();server.wait()
