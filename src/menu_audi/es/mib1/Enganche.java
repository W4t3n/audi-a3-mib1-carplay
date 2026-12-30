/* SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
 * mib1-carplay - Enganche: pone el FiltroRuleta en el menu de Audi. Probado en el coche (29-12-2026).
 * Nunca lanza un error hacia fuera: si algo falla, el menu de Audi sigue como si esto no estuviera. */
package es.mib1;

import de.audi.atip.activator.AbstractActivator;
import org.osgi.framework.BundleContext;

public final class Enganche extends AbstractActivator implements Runnable {
    static String FICHERO = "/dev/shmem/mib1_carplay_visible";
    static String CARPETA = "/mnt/ols/mib1";            /* las marcas de gancho.sh; /mnt/app es de solo lectura */
    static int ESPERA_MS = 1000, INTENTOS = 180, ASIENTA_MS = 15000;
    volatile FiltroRuleta filtro;

    public void start(BundleContext c) {
        try {
            super.start(c);
            Thread t = new Thread(this, "mib1-enganche");
            t.setDaemon(true);
            t.setPriority(Thread.MIN_PRIORITY + 1);
            t.start();                               /* en su propio hilo: no retrasa el arranque del menu */
        } catch (Throwable t) { }
    }
    public void stop(BundleContext c) {
        try {
            FiltroRuleta f = filtro;
            if (f != null) { f.para(); framework.getHMIService().getEventDispatcherAdmin().removeEventFilter(f); }
            super.stop(c);
        } catch (Throwable t) { }
    }
    /* el menu lleva un rato funcionando con esto dentro: se quitan las marcas de gancho.sh. Si el menu se cayera antes,
     * la marca se queda y el siguiente encendido es de fabrica */
    private void confirma() {
        try {
            Thread.sleep(ASIENTA_MS);
            new java.io.File(CARPETA, "probando").delete();
            new java.io.File(CARPETA, "fallo").delete();
        } catch (Throwable t) { }
    }
    public void run() {
        for (int i = 0; i < INTENTOS && filtro == null; i++) {
            try {
                FiltroRuleta f = new FiltroRuleta(FICHERO);
                framework.getHMIService().getEventDispatcherAdmin().addEventFilter(f);
                filtro = f;
            } catch (Throwable t) {                  /* el menu todavia no esta listo */
                try { Thread.sleep(ESPERA_MS); } catch (InterruptedException e) { return; }
            }
        }
        confirma();
        if (filtro != null) filtro.run();
    }
}
