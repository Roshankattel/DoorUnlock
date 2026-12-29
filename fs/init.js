load('api_config.js');
load('api_timer.js');
load('api_gpio.js');
load('api_sys.js');
load('api_rpc.js');
load('api_dash.js');
load('api_events.js');

let F_reset = ffi('void mgos_config_reset(int)');

let ping = 0;
let ledPin = Cfg.get('hardware.ledPin');
let relayPin = Cfg.get('hardware.relayPin');
let relayStat = Cfg.get('hardware.initialRelayStat'); //initial status of relay
let reset = 0;
let reset_id;

GPIO.setup_output(relayPin, relayStat);
GPIO.setup_output(ledPin, 0);

let startBlink = function () {
  GPIO.blink(ledPin, 500, 500);
};

let stopBlink = function () {
  GPIO.blink(ledPin, 0, 0);
  GPIO.write(ledPin, 1);
};

startBlink();

function unlock() {
  GPIO.write(relayPin, !relayStat);
  GPIO.write(ledPin, false);
  print('Door lock open');
  Timer.set(Cfg.get('hardware.pulseTm'), 0, function () {
    print('Door lock closed');
    GPIO.write(relayPin, relayStat);
    GPIO.write(ledPin, true);
  }, null);
}

if (Cfg.get('hardware.unlock')) {
  unlock();
  Cfg.set({ hardware: { unlock: false } });
}

RPC.addHandler('Wifi.Unlock', function () {
  unlock();
  return { success: true, message: 'Door Opened' };
});

RPC.addHandler('Factory.reset', function () {
  F_reset(9);
  Sys.reboot(0);
});

Event.addHandler(Event.CLOUD_DISCONNECTED, function (ev, evdata, ud) {
  if (reset === 1) {
    reset = reset + 1;
    let now = Timer.now();
    let time = Timer.fmt('%F %T', now);
    print("cloud Disconnected,Going to reboot!", time);
    reset_id = Timer.set(300000, 0, function () {
      Sys.reboot(0);
    }, null);
  }
}, null);

Event.addHandler(Event.CLOUD_CONNECTED, function (ev, evdata, ud) {
  if (reset > 0) {
    print("cloud connected");
    Timer.del(reset_id);
  }
  stopBlink();
  reset = 1;
}, null);