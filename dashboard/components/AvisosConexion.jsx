export default function AvisosConexion({ avisos }) {
  if (avisos.length === 0) return null;
  return (
    <div className="avisos" role="status" aria-live="polite">
      {avisos.map((a) => (
        <p key={a.id} className={`aviso aviso-${a.nivel}`}>
          {a.texto}
        </p>
      ))}
    </div>
  );
}
