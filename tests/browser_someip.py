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
        page.locator('#someipView [data-view=rpc]').click()
        page.get_by_label('demo.Perception.health 模式',exact=True).select_option('write')
        page.get_by_label('demo.Perception 方法名',exact=True).fill('check')
        page.get_by_role('button',name='新增方法').click()
        page.get_by_label('demo.Perception.check.request',exact=True).select_option('demo.Health@1.0.0')
        page.get_by_label('demo.Perception.check.response',exact=True).select_option('demo.Health@1.0.0')
        page.locator('#someipView [data-view=network]').click();page.get_by_label('sd.ttl',exact=True).fill('4')
        page.locator('#someipView [data-view=hosts]').click();assert page.get_by_label('local.address',exact=True).input_value()=='127.0.0.1'
        page.locator('#someipView [data-view=queues]').click();page.get_by_label('state.queue_samples',exact=True).fill('32')
        page.locator('#apply').click();page.locator('#dialog').wait_for(state='hidden')
        assert page.evaluate('model.deployment.someip.sd.ttl')==4
        service=page.evaluate("model.deployment.someip.services['demo.Perception']")
        assert service['events']['2']['getter_id']==1 and service['events']['2']['setter_id']==2
        assert service['methods']['check']['request']['ref']=='demo.Health' and service['methods']['check']['method_id']==3
        assert page.evaluate('model.deployment.policies.state.queue_samples')==32
        page.locator('#validate').click();page.wait_for_function("document.getElementById('status').textContent==='校验通过'")
        def toggle_ara(enabled):
            page.locator('#serviceModel').click()
            assert 'Method　check' in page.locator('#dialog').inner_text()
            assert 'Field　health' in page.locator('#dialog').inner_text()
            page.locator('#araCom').set_checked(enabled)
            page.locator('#apply').click()
            page.locator('#dialog').wait_for(state='hidden')
        toggle_ara(True)
        contract=page.evaluate('model.project.service_interfaces[0]')
        assert contract['methods']['check']['request']['ref']=='demo.Health'
        assert contract['fields'][0]['setter'] and len(contract['events'])==1
        assert 'request' not in page.evaluate("model.deployment.someip.services['demo.Perception'].methods.check")
        page.locator('#deployment').click()
        page.locator('#someipView [data-view=rpc]').click()
        page.get_by_label('demo.Perception.health 模式',exact=True).select_option('read')
        page.locator('#apply').click()
        page.locator('#dialog').wait_for(state='hidden')
        assert not page.evaluate('model.project.service_interfaces[0].fields[0].setter')
        toggle_ara(False)
        assert page.evaluate("model.deployment.someip.services['demo.Perception'].methods.check.request.ref")=='demo.Health'
        for _ in range(5):page.locator('#undo').click()
        assert page.evaluate('JSON.stringify(model)')==original
        page.locator('#deployment').click();page.locator('#qosView').wait_for();page.locator('#dialog').evaluate('(d)=>d.close()')
        assert not errors,errors
        browser.close();print('SOME/IP browser: passed')
finally:server.terminate();server.wait(timeout=10)
