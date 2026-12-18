"""With Playwright and the configured SDK, run in an isolated loopback network."""
import sys
from pathlib import Path
import subprocess
import threading
from playwright.sync_api import sync_playwright

root = Path(__file__).resolve().parents[1]
sys.path.insert(0, str(root/'tools'))
from amw_tool.cli import configuration
from amw_tool.server import create_server

server = create_server(root/'examples/amw1/project.cm.json', configuration(), 0)
threading.Thread(target=server.serve_forever,daemon=True).start()
with server, sync_playwright() as driver:
    browser = driver.chromium.launch(headless=True,args=['--no-sandbox'])
    page = browser.new_page()
    page.goto(f'http://127.0.0.1:{server.server_port}')
    page.wait_for_function("document.getElementById('status').textContent.includes('就绪')")
    with page.expect_popup() as popup:
        page.click('#openMonitor')
    app = popup.value
    errors=[]
    app.on('pageerror',lambda e:errors.append(str(e)))
    app.locator('.route button').nth(1).click()
    assert 'AMW Binary V1' in app.inner_text('#mode')
    app.click('#none')
    app.locator('.route input').nth(1).check()
    app.click('#toggle')
    app.wait_for_selector('#status:is([data-state=running],[data-state=error])',timeout=240000)
    assert app.get_attribute('#status','data-state')=='running',app.inner_text('#status')
    if len(sys.argv)>1:
        with subprocess.Popen([sys.argv[1]]) as publisher:
            app.wait_for_function("document.querySelector('#fields').textContent.includes('Active')",timeout=8000)
            assert app.text_content('#hex').startswith('41 4d 57 31')
            app.locator('#fields button:visible').last.click()
            app.wait_for_selector('canvas')
            app.click('#pause')
            sample=app.inner_text('#fields')
            app.wait_for_timeout(500)
            assert app.inner_text('#fields')==sample
            app.click('#pause')
    app.click('#toggle')
    app.wait_for_selector('#status[data-state=stopped]')
    assert not errors,errors
    browser.close()
    server.shutdown()
print('Monitor browser test passed')
