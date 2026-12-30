import os
from playwright.sync_api import sync_playwright
from pathlib import Path
import json
with sync_playwright() as p:
    b=p.chromium.launch(executable_path=os.getenv('CHROME'),args=['--no-sandbox'])
    for width in (375,1280):
        page=b.new_page(viewport=dict(width=width,height=870))
        actions=[]
        def handler(r):
            m=r.request.url.split('/')[-1]
            if not m:
                return r.fulfill(content_type='text/html',body=Path('portal/index.html').read_text())
            if r.request.method!='POST': return r.abort()
            args=r.request.post_data_json
            actions.append((m,args))
            r.fulfill(json={'Config.Get':{'hardware':{'pulseTm':100},'wifi':{'sta':{'ssid':'Unit'}}},
                'Wifi.Status':{'connected':True,'ip':'192.168.1.5','rssi':-48,'cloud':True},
                'Wifi.Scan':[{'ssid':'<Lab>','rssi':-49}]}.get(m,True))
        page.route('**/*',handler)
        page.set_default_timeout(3500)
        page.goto('http://192.168.4.1/')
        page.wait_for_selector('#dynamic-list a',state='attached')
        assert page.evaluate('document.documentElement.scrollWidth<=innerWidth')
        page.click('.wifi-btn')
        page.click('#dynamic-list a')
        assert page.input_value('#ssid')=='<Lab>'
        page.fill('#PD','0')
        page.click('#initstat')
        assert actions[-1][0]!='Wifi.Unlock'
        page.fill('#PD','350')
        page.click('#initstat')
        page.wait_for_timeout(200)
        assert actions[-1]==('Wifi.Unlock',{'pulseTm':350})
        page.fill('#pass','test-12345')
        page.fill('#token','test-token')
        page.click('#save')
        page.wait_for_timeout(250)
        assert actions[-1]==('Config.Save',{'reboot':True})
        assert actions[-2][1]['config']['hardware']['pulseTm']==350
        print('PASS',width)
    b.close()
