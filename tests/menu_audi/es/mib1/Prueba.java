// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
package es.mib1;
import de.audi.atip.activator.AbstractActivator;
import de.audi.atip.base.IFrameworkAccess;
import de.audi.atip.hmi.HMIService;
import de.audi.atip.hmi.event.*;
import de.esolutions.fw.util.commons.job.IJobFilter;
import java.io.*;
public class Prueba {
    static int mal, n;
    static void ok(String q, boolean b) { n++; if (!b) mal++; System.out.println((b ? "ok   " : "MAL  ") + q); }
    static long reloj = 1000000000000L;
    static void toca(File f) throws Exception { new FileOutputStream(f, true).close(); f.setLastModified(reloj += 1000); }
    static boolean llega(FiltroRuleta f, int id, int t) { int a = f.pasan.size(); f.enqueue(new KeyEvent(id, t), 0); return f.pasan.size() > a; }
    public static void main(String[] a) throws Exception {
        final File s = File.createTempFile("mib1", ".senal"); s.delete();
        FiltroRuleta f = new FiltroRuleta(s.getPath());
        f.mira();
        ok("sin CarPlay, el giro llega a Audi", llega(f, 10403, 17));
        ok("sin CarPlay, BACK llega a Audi", llega(f, 10401, 15) && llega(f, 10402, 15));
        ok("pulsar antes de CarPlay llega", llega(f, 10401, 17));
        toca(s); f.mira();
        ok("...y su soltar tambien, aunque CarPlay ya se vea", llega(f, 10402, 17));
        ok("con CarPlay, el giro no llega", !llega(f, 10403, 17));
        ok("con CarPlay, pulsar no llega", !llega(f, 10401, 17));
        ok("con CarPlay, soltar no llega", !llega(f, 10402, 17));
        ok("con CarPlay, BACK no llega", !llega(f, 10401, 15));
        ok("con CarPlay, las demas teclas si llegan", llega(f, 10401, 9) && llega(f, 10402, 9) && llega(f, 10403, 16));
        f.enqueue("otra cosa", 3); ok("lo que no es tecla pasa", f.pasan.contains("otra cosa"));
        int a0 = f.pasan.size(); f.enqueue(null, 3); ok("un nulo pasa sin romper", f.pasan.size() == a0 + 1);
        for (int i = 0; i < 14; i++) f.mira();
        ok("a los 2,8 s sin senal sigue activo", f.activo());
        f.mira(); ok("a los 3 s sin senal, Audi recupera la ruleta", !f.activo() && llega(f, 10403, 17));
        ok("el soltar de una pulsacion que se quedo el filtro no llega", !llega(f, 10402, 15));
        toca(s); f.mira(); ok("vuelve la senal: activo", f.activo());
        s.setLastModified(5000); f.mira(); ok("la hora salta atras (GPS): sigue bien", f.activo());
        for (int i = 0; i < 20; i++) f.mira();
        FileOutputStream o = new FileOutputStream(s); o.write(1); o.write(1); o.close(); s.setLastModified(5000); f.mira();
        ok("cambia solo el tamano, con la misma fecha: activo", f.activo());
        s.delete(); f.mira(); ok("se borra la senal: Audi la recupera al momento", !f.activo());
        toca(s); FiltroRuleta g = new FiltroRuleta(s.getPath()); g.mira();
        ok("una senal vieja de antes no lo activa", !g.activo());

        final int[] veces = { 0 }; final IJobFilter[] puesto = { null };
        final EventDispatcherAdmin ad = new EventDispatcherAdmin() {
            public void addEventFilter(IJobFilter x) { puesto[0] = x; } public void removeEventFilter(IJobFilter x) { if (puesto[0] == x) puesto[0] = null; } };
        AbstractActivator.PEGA = new IFrameworkAccess() { public HMIService getHMIService() {
            if (++veces[0] < 4) return null;
            return new HMIService() { public EventDispatcherAdmin getEventDispatcherAdmin() { return ad; } }; } };
        Enganche.FICHERO = s.getPath(); Enganche.ESPERA_MS = 20; Enganche.ASIENTA_MS = 100;
        File carp = File.createTempFile("mib1", ".d"); carp.delete(); carp.mkdir(); Enganche.CARPETA = carp.getPath();
        File m1 = new File(carp, "probando"), m2 = new File(carp, "fallo"); m1.createNewFile(); m2.createNewFile();
        for (int i = 0; i < 3; i++) de.audi.tghu.development.Pega.veces[i] = 0;
        de.audi.tghu.development.Activator act = new de.audi.tghu.development.Activator(); long t0 = System.currentTimeMillis(); act.start(null);
        java.lang.reflect.Field campo = act.getClass().getDeclaredField("nuestro"); campo.setAccessible(true); Enganche e = (Enganche) campo.get(act);
        int[] v = de.audi.tghu.development.Pega.veces; ok("el menu verde de Audi arranca igual que antes", v[0] == 1 && v[1] == 1 && v[2] == 1);
        ok("el enganche no retrasa el arranque", System.currentTimeMillis() - t0 < 200);
        Thread.sleep(500); ok("se engancha cuando el menu esta listo", puesto[0] != null && veces[0] == 4);
        ok("menu en marcha: se quitan las marcas de prueba", !m1.exists() && !m2.exists()); carp.delete();
        toca(s); Thread.sleep(500); ok("activo de verdad, con su hilo", e.filtro.activo());
        act.stop(null); ok("se quita limpio", puesto[0] == null && !e.filtro.activo());
        AbstractActivator.PEGA = null; Enganche.INTENTOS = 3; Enganche z = new Enganche(); z.start(null); Thread.sleep(200); z.stop(null);
        ok("si el menu nunca esta listo, se rinde sin romper nada", z.filtro == null);
        s.delete(); System.out.println(mal == 0 ? "TODO OK (" + n + ")" : "FALLAN " + mal); System.exit(mal);
    }
}
