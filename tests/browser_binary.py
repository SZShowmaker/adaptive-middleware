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
            page.locator('#deployment').click();page.locator('#qosView [data-view=global]').click()
        def apply():
            page.locator('#apply').click();page.locator('#dialog').wait_for(state='hidden')
        def field(key):
            return page.get_by_label(key,exact=True)
        mode=page.locator('#payloadMode')
        assert mode.inner_text()=='Fast DDS · Binary · Raw · 1 MiB'
        page.locator('#typesTab').click();page.locator('#newType').click()
        assert '不生成业务 DTO' in page.locator('#dialogBody').inner_text()
        page.locator('#cancel').click()
        messages=[]
        page.once('dialog',lambda d:(messages.append(d.message),d.dismiss()))
        page.select_option('#binding','vsomeip')
        assert 'Bytes' in messages[0] and 'vSomeIP · Typed' in messages[0]
        assert page.evaluate('JSON.stringify(model)')==original
        page.click('#deployment')
        assert field('data_sharing.kind').is_disabled()
        assert field('data_sharing.directory').is_disabled()
        assert field('representation.kinds[0]').is_disabled()
        page.select_option('#qosScope','reader')
        assert field('type_consistency.force_type_validation').is_disabled()
        page.select_option('#qosScope','topic')
        assert field('representation.kinds[0]').is_disabled()
        field('reliability.kind').select_option('reliable')
        assert page.locator('#apply').is_disabled()
        assert 'reject' in page.locator('.mode-conflict').inner_text()
        page.get_by_role('button',name='按 binary 要求修正').click()
        page.get_by_text('中间件队列（与 DDS 历史缓存独立）',exact=True).click()
        assert field('overflow').input_value()=='reject'
        discard=field('overflow').locator('option[value=discard_oldest]')
        assert discard.evaluate('option=>option.disabled')
        field('reliability.kind').select_option('best_effort')
        assert not discard.evaluate('option=>option.disabled')
        page.click('#cancel')
        assert page.evaluate('JSON.stringify(model)')==original
        global_settings()
        assert page.get_by_label('fastdds.payload_mode',exact=True).input_value()=='binary'
        assert field('fastdds.codec').input_value()=='raw'
        field('fastdds.codec').select_option('pcb1');apply()
        assert page.evaluate('model.deployment.fastdds.codec')=='pcb1'
        assert mode.inner_text()=='Fast DDS · Binary · PCB1 · 1 MiB'
        page.click('#undo');global_settings()
        assert page.get_by_label('fastdds.max_payload_bytes',exact=True).input_value()=='1048576'
        apply();assert page.evaluate('JSON.stringify(model)')==original
        global_settings();page.get_by_label('fastdds.max_payload_bytes',exact=True).fill('65556');apply()
        assert page.evaluate('model.deployment.fastdds.max_payload_bytes')==65556
        assert mode.inner_text()=='Fast DDS · Binary · Raw · 65556 B'
        page.locator('#undo').click();assert page.evaluate('JSON.stringify(model)')==original
        page.locator('#redo').click()
        mode.click();field('fastdds.payload_mode').select_option('typed')
        assert not field('fastdds.max_payload_bytes').count()
        page.click('#qosView [data-view=policies]')
        page.select_option('#qosLevel','all')
        field('data_sharing.kind').select_option('auto')
        field('representation.kinds[0]').select_option('xcdr2')
        page.select_option('#qosScope','reader')
        field('type_consistency.force_type_validation').check()
        apply()
        assert page.evaluate('model.deployment.fastdds.payload_mode')=='typed'
        assert mode.inner_text()=='Fast DDS · Typed'
        typed=page.evaluate('JSON.stringify(model)')
        mode.click();field('fastdds.payload_mode').select_option('binary')
        assert field('fastdds.max_payload_bytes').input_value()=='65556'
        assert page.locator('#apply').is_disabled()
        assert page.locator('.mode-conflict li').count()==3
        field('fastdds.payload_mode').select_option('typed')
        apply()
        assert page.evaluate('JSON.stringify(model)')==typed
        mode.click();field('fastdds.payload_mode').select_option('binary')
        page.get_by_role('button',name='按 binary 要求修正').click()
        apply()
        assert page.evaluate('model.deployment.policies.state')=={}
        page.locator('#undo').click()
        assert page.evaluate('JSON.stringify(model)')==typed
        page.locator('#undo').click()
        global_settings();page.get_by_label('fastdds.max_payload_bytes',exact=True).fill('0')
        page.once('dialog',lambda d:d.accept());page.locator('#apply').click()
        page.wait_for_function("document.getElementById('qosError').textContent.length>0")
        page.get_by_label('fastdds.max_payload_bytes',exact=True).fill('65556');apply()
        page.locator('#validate').click();page.wait_for_function("document.getElementById('status').textContent==='校验通过'")
        page.locator('#generate').click();page.wait_for_function("document.getElementById('status').textContent.startsWith('生成完成')",timeout=180000)
        kit=ROOT/'out/delivery/binary_demo/AmwKit'
        assert (kit/'generated/endpoints/worker.cpp').is_file()
        assert not any((kit/'generated'/f).exists() for f in ('types.hpp','apps.cpp','qos.hpp'))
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
