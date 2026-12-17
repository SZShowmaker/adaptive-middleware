"""Optional browser coverage; only edits in-memory models, no user projects."""
from pathlib import Path
import os,subprocess,sys,time,urllib.request
from playwright.sync_api import sync_playwright
ROOT=Path(__file__).resolve().parents[1]
server=subprocess.Popen([os.environ.get("AMW_PYTHON","python3"),str(ROOT/'amw'),'gui','--port','18772'],cwd=ROOT,stdout=subprocess.DEVNULL)
try:
    for _ in range(100):
        try:urllib.request.urlopen('http://127.0.0.1:18772',timeout=1);break
        except Exception:time.sleep(.1)
    with sync_playwright() as p:
        browser=p.chromium.launch(headless=True,args=['--no-sandbox']);page=browser.new_page();errors=[]
        page.on('pageerror',lambda e:errors.append(str(e)))
        page.goto('http://127.0.0.1:18772');page.wait_for_function("document.getElementById('status').textContent.includes('就绪')")
        original=page.evaluate('JSON.stringify(model)')
        messages=[]
        page.once('dialog',lambda d:(messages.append(d.message),d.accept()));page.locator('#binding').select_option('vsomeip');page.locator('#someipView').wait_for()
        assert 'Fast DDS · Typed → vSomeIP · Typed' in messages[0]
        assert page.locator('#payloadMode').inner_text()=='vSomeIP · Typed'
        page.get_by_label('demo.Perception.frame.transport',exact=True).select_option('tcp')
        page.get_by_label('demo.Perception.frame.event_id',exact=True).fill('32770')
        page.once('dialog',lambda d:d.accept());page.locator('#apply').click();page.wait_for_function("document.getElementById('someipError').textContent.includes('duplicate')")
        page.get_by_label('demo.Perception.frame.event_id',exact=True).fill('32769')
        page.locator('#someipView [data-view=network]').click();page.get_by_label('sd.ttl',exact=True).fill('4')
        page.locator('#someipView [data-view=hosts]').click();assert page.get_by_label('local.address',exact=True).input_value()=='127.0.0.1'
        page.locator('#someipView [data-view=queues]').click();page.get_by_label('state.queue_samples',exact=True).fill('32')
        page.locator('#apply').click();page.locator('#dialog').wait_for(state='hidden')
        assert page.evaluate('model.deployment.someip.sd.ttl')==4
        assert page.evaluate('model.deployment.policies.state.queue_samples')==32
        page.locator('#validate').click();page.wait_for_function("document.getElementById('status').textContent==='校验通过'")
        page.locator('#undo').click();page.locator('#undo').click();assert page.evaluate('JSON.stringify(model)')==original
        page.locator('#deployment').click();page.locator('#qosView').wait_for();page.locator('#dialog').evaluate('(d)=>d.close()')
        assert not errors,errors
        browser.close();print('SOME/IP browser: passed')
finally:server.terminate();server.wait(timeout=10)
