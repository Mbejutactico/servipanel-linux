# systemd falso por D-Bus para probar fallos que con systemd real son difíciles de provocar
# (servicio colgado, permiso denegado, systemd que desaparece). Lo usa tests/fallos.sh.
import asyncio, sys, time
from dbus_next.aio import MessageBus
from dbus_next.service import ServiceInterface, method, dbus_property, PropertyAccess
from dbus_next import BusType, DBusError, Variant
from dbus_next.constants import MessageType

UNITS = {}
def esc(name):
    out = ""
    for ch in name:
        out += ch if ch.isalnum() else "_%02x" % ord(ch)
    return out

class UnitIface(ServiceInterface):
    def __init__(self, st): super().__init__("org.freedesktop.systemd1.Unit"); self.st = st
    @dbus_property(access=PropertyAccess.READ)
    def LoadState(self) -> "s": return self.st["load"]
    @dbus_property(access=PropertyAccess.READ)
    def ActiveState(self) -> "s": return self.st["active"]
    @dbus_property(access=PropertyAccess.READ)
    def SubState(self) -> "s": return "running" if self.st["active"] == "active" else "dead"
    @dbus_property(access=PropertyAccess.READ)
    def UnitFileState(self) -> "s": return self.st["file"]
    @dbus_property(access=PropertyAccess.READ)
    def Description(self) -> "s": return "Mock " + self.st["name"]
    @dbus_property(access=PropertyAccess.READ)
    def ActiveEnterTimestamp(self) -> "t": return self.st["since"]

class ServiceIfaceX(ServiceInterface):
    def __init__(self, st): super().__init__("org.freedesktop.systemd1.Service"); self.st = st
    @dbus_property(access=PropertyAccess.READ)
    def MainPID(self) -> "u": return 1234 if self.st["active"] == "active" else 0
    @dbus_property(access=PropertyAccess.READ)
    def Result(self) -> "s": return self.st["result"]
    @dbus_property(access=PropertyAccess.READ)
    def MemoryCurrent(self) -> "t": return 50 * 1024 * 1024 if self.st["active"] == "active" else 2**64 - 1
    @dbus_property(access=PropertyAccess.READ)
    def CPUUsageNSec(self) -> "t": return int((time.time() % 1000) * 1e8) if self.st["active"] == "active" else 2**64 - 1

class Manager(ServiceInterface):
    def __init__(self, bus): super().__init__("org.freedesktop.systemd1.Manager"); self.bus = bus
    def unit(self, name):
        if name not in UNITS:
            st = {"name": name, "load": "not-found", "active": "inactive", "file": "", "since": 0, "result": "success"}
            UNITS[name] = st
            path = "/org/freedesktop/systemd1/unit/" + esc(name)
            self.bus.export(path, UnitIface(st)); self.bus.export(path, ServiceIfaceX(st))
        return UNITS[name]
    @method()
    async def LoadUnit(self, name: "s") -> "o":
        if name.startswith("lento"): await asyncio.sleep(10)     # systemd colgado
        self.unit(name); return "/org/freedesktop/systemd1/unit/" + esc(name)
    def job(self, name, verb):
        st = self.unit(name)
        if st["load"] != "loaded": raise DBusError("org.freedesktop.systemd1.NoSuchUnit", f"Unit {name} not found.")
        if name.startswith("denied"): raise DBusError("org.freedesktop.DBus.Error.InteractiveAuthorizationRequired", "Interactive authentication required.")
        if verb in ("start", "restart"):
            st["active"] = "activating"
            async def later():
                await asyncio.sleep(0.4)
                if name.startswith("falla"): st["active"], st["result"] = "failed", "exit-code"
                else: st["active"], st["since"] = "active", int(time.time() * 1e6)
            asyncio.get_event_loop().create_task(later())
        else:
            st["active"] = "inactive"
        return "/org/freedesktop/systemd1/job/1"
    @method()
    def StartUnit(self, name: "s", mode: "s") -> "o": return self.job(name, "start")
    @method()
    def StopUnit(self, name: "s", mode: "s") -> "o": return self.job(name, "stop")
    @method()
    def RestartUnit(self, name: "s", mode: "s") -> "o": return self.job(name, "restart")
    @method()
    def EnableUnitFiles(self, files: "as", runtime: "b", force: "b") -> "ba(sss)":
        for f in files: self.unit(f)["file"] = "enabled"
        return [False, []]
    @method()
    def DisableUnitFiles(self, files: "as", runtime: "b") -> "a(sss)":
        for f in files: self.unit(f)["file"] = "disabled"
        return []
    @method()
    def Reload(self): pass

async def main():
    bus = await MessageBus(bus_address=sys.argv[1]).connect()
    m = Manager(bus)
    for name, active, file in [("mariadb.service", "active", "enabled"), ("postgresql.service", "inactive", "disabled"),
                               ("falla.service", "inactive", "disabled"), ("denied.service", "inactive", "disabled")]:
        st = m.unit(name); st.update(load="loaded", active=active, file=file, since=int((time.time() - 3700) * 1e6))
    bus.export("/org/freedesktop/systemd1", m)
    await bus.request_name("org.freedesktop.systemd1")
    print("listo", flush=True)
    await asyncio.Event().wait()

asyncio.run(main())
