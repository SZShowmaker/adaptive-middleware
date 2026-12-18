"""One editor-owned observer. Only run the executable built in our private workspace."""
import ipaddress
import json
import os
from pathlib import Path
import secrets
import signal
import subprocess
import tempfile
import threading
import time

from .generate import generate
from .model import validate
from .monitor_generate import catalog


def options(meta, data):
    only = data.get('only')
    keys = {entry['key'] for entry in meta['routes']}
    if not isinstance(only, list) or not only or not all(k in keys for k in only):
        raise ValueError('请选择有效的消息')
    result = ['--stdin']
    if meta['mode'] == 'someip':
        if data.get('host') not in meta['hosts']:
            raise ValueError('请选择有本地路由管理器的主机')
        result.extend(['--host', data['host']])
    for key in ('interface', 'peer'):
        if data.get(key):
            if key == 'peer' and meta['mode'] == 'someip':
                raise ValueError('SOME/IP 使用工程中的服务发现配置')
            result.extend(['--'+key, str(ipaddress.IPv4Address(data[key]))])
    if set(only) != keys:
        for key in sorted(set(only)):
            result.extend(['--only', key])
    return result


class Session:
    def __init__(self, config):
        self.config = config
        self.lock = threading.Lock()
        self.cancel = threading.Event()
        self.worker = self.workspace = self.cached = None
        self.closed = False
        self.sid = None

    def request(self, action, data):
        if action in ('catalog', 'start'):
            model = validate(data['bundle'])
            meta = catalog(model)
            if action == 'catalog':
                return meta
            args = options(meta, data)
            with self.lock:
                if self.closed or self.worker and self.worker.is_alive():
                    raise ValueError('已有监控任务，请先在原窗口停止')
                self.sid = secrets.token_hex(16)
                self.last_poll = time.monotonic()
                self.cancel.clear()
                self.rows = {}
                self.status, self.detail = 'building', '正在生成监控程序'
                self.worker = threading.Thread(target=self.run, args=(model, meta, args), daemon=True)
                self.worker.start()
                return {'session': self.sid}
        with self.lock:
            if not self.sid or data.get('session') != self.sid or action not in ('state', 'stop'):
                raise ValueError('监控会话已失效')
            self.last_poll = time.monotonic()
            if action == 'stop':
                self.cancel.set()
            return dict(status=self.status, detail=self.detail, rows=dict(self.rows))

    def update(self, status, detail):
        with self.lock:
            self.status, self.detail = status, detail

    def is_set(self):
        return self.cancel.is_set() or time.monotonic()-self.last_poll > 90

    def build(self, command):
        with tempfile.TemporaryFile() as log, subprocess.Popen(
                command, stdout=log, stderr=subprocess.STDOUT, start_new_session=os.name=='posix') as proc:
            deadline = time.monotonic()+900
            while proc.poll() is None:
                if self.is_set() or time.monotonic()>deadline:
                    if os.name == 'posix':
                        os.killpg(proc.pid, signal.SIGKILL)
                    else:
                        subprocess.run(['taskkill','/T','/F','/PID',str(proc.pid)], capture_output=True)
                        proc.kill()
                    raise RuntimeError('监控程序编译超时或已取消')
                self.cancel.wait(.2)
            if proc.returncode:
                log.seek(max(0, log.tell()-3000))
                raise RuntimeError(log.read().decode(errors='replace'))

    def prepare(self, model, meta):
        if self.cached and self.cached[0] == meta['digest']:
            return self.cached[1]
        if self.workspace:
            self.workspace.cleanup()
        self.cached = None
        self.workspace = tempfile.TemporaryDirectory(prefix='amw-observer-')
        root = Path(self.workspace.name)
        kit, build = root/'kit', root/'build'
        generate(model, kit, self.config, self)
        self.update('building', '正在配置 CMake')
        self.build(['cmake','-S',kit,'-B',build,'-DCMAKE_BUILD_TYPE=Release'])
        self.update('building', '正在编译 amw_monitor，首次启动需要一些时间')
        self.build(['cmake','--build',build,'--config','Release','--target','amw_monitor','--parallel','3'])
        name = 'amw_monitor.exe' if os.name == 'nt' else 'amw_monitor'
        exe = build/name if (build/name).is_file() else build/'Release'/name
        if not exe.is_file():
            raise RuntimeError('未找到监控程序')
        self.cached = (meta['digest'], exe)
        return exe

    def consume(self, pipe, keys):
        for line in pipe:
            try:
                row = json.loads(line)
            except ValueError:
                continue  # Native libraries can also print diagnostic lines.
            if not isinstance(row, dict) or 'received' not in row or row.get('key') not in keys:
                continue
            key = row['key']
            with self.lock:
                self.status, self.detail = 'running', '监控中'
                self.rows[key] = {**self.rows.get(key, {}), **row}

    def observe(self, exe, args, keys):
        self.update('starting', '正在创建订阅')
        with tempfile.TemporaryFile() as log, subprocess.Popen(
                [exe, *args], cwd=exe.parent, stdin=subprocess.PIPE, stdout=subprocess.PIPE,
                stderr=log, text=True, encoding='utf-8', errors='replace') as proc:
            reader = threading.Thread(target=self.consume, args=(proc.stdout, keys), daemon=True)
            reader.start()
            try:
                while proc.poll() is None and not self.is_set() and reader.is_alive():
                    self.cancel.wait(.2)
            finally:
                if proc.poll() is None:
                    proc.stdin.close()
                    try:
                        proc.wait(timeout=6)
                    except subprocess.TimeoutExpired:
                        proc.kill()
                        proc.wait()
                reader.join()
            if not self.is_set():
                log.seek(max(0, log.tell()-2000))
                raise RuntimeError(log.read().decode(errors='replace') or f'监控程序已退出 ({proc.returncode})')

    def run(self, model, meta, args):
        try:
            exe = self.prepare(model, meta)
            if not self.is_set():
                self.observe(exe, args, {r['key'] for r in meta['routes']})
        except Exception as exc:
            if not self.is_set():
                self.update('error', str(exc))
                return
        self.update('stopped', '已停止')

    def close(self):
        with self.lock:
            self.closed = True
            self.cancel.set()
        if self.worker:
            self.worker.join()
        if self.workspace:
            self.workspace.cleanup()
